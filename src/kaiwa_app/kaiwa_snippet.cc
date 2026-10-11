#include "kaiwa_snippet.hh"
#include "nihongo/sentence_search.hh"
#include "popup_text.hh"
#include "lookup_log.hh"
#include "kana_proc.hh"
#include "nihongo/unicode_convert.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/grammar/constructions.hh"
#include "logger/log.hpp"
#include <cstdint>
#include <algorithm>
#include <map>
#include <set>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>
#include "metrics/profiler.hh"

SnippetProcessor::SnippetProcessor() : shouldStop_(false), isLoading_(false), fetchExamples_(true)
{
    RECORD_CALL();
    const int32_t maxSnippets = 3;
    snipQ_.reset(new BlockingReaderWriterQueue<SnippetRequest>(maxSnippets));
    resultsQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    workerThread_ = std::thread(&SnippetProcessor::workerThread, this);
    // info_ is default-initialised to an empty shared SnippetInfo.
}

SnippetProcessor::~SnippetProcessor()
{
    // Tell the worker first: it polls shouldStop_ every 100 ms, and without
    // this the join below waited on a thread that would never finish. Both
    // shells call stop() before exiting; kaiwa_bench did not, and hung in
    // this destructor at exit with its report already written (2026-09-25).
    stop();
    if (workerThread_.joinable())
    {
        workerThread_.join();
    }
}

namespace
{
std::atomic<bool> s_processorConstructed{false};
} // namespace

SnippetProcessor &SnippetProcessor::get()
{
    RECORD_CALL();
    static SnippetProcessor instance;
    s_processorConstructed.store(true, std::memory_order_release);
    return instance;
}

bool SnippetProcessor::exists()
{
    return s_processorConstructed.load(std::memory_order_acquire);
}

void SnippetProcessor::workerThread()
{
    RECORD_CALL();
    LOG_DEBUG("Snippet processor thread started\n");

    // Initialise DictSearch on the worker thread so it doesn't block the
    // GUI during startup (opening the SQLite DB + ensureIndexes + ANALYZE
    // can take several seconds).
    auto initialized = std::make_unique<Search::DictSearch>();
    {
        Kaiwa::Metrics::SqlLock lock(searchMutex_);
        search_ = std::move(initialized);
    }
    LOG_DEBUG("DictSearch initialised on worker thread\n");
    // The lookup history opens the user database — also worker-side, so the
    // GUI never waits on it (#368).
    lookupLog_ = std::make_unique<Notes::LookupLog>();

    // Pre-warm the tokenizer surface index (#268) so its one-time build
    // (~0.5 s bulk load) happens here instead of on the first capture.
    if (search_->jmdict)
    {
        Kaiwa::Metrics::SqlRequestScope requestMetrics("tokenizer-warmup");
        Kaiwa::Metrics::SqlLock lock(searchMutex_);
        Tokenizer::JMDictTokenizerDict warmup(search_->jmdict.get());
        warmup.contains(U"の");
    }

    SnippetRequest request;
    while (!shouldStop_)
    {
        // One lookup that fails is that word's empty card, not the end of
        // the program (owner, 2026-09-28); a failed prefetch is only logged.
        bool serving = false;
        try
        {
            // A real lookup first, always. Only when none is waiting does the
            // worker spend its time on the prefetch; only when there is no
            // prefetch either does it block. The blocking wait wakes at once
            // on a lookup, and the timeout bounds how long a fresh prefetch
            // can wait to start.
            if (!snipQ_->try_dequeue(request))
            {
                if (runExampleWords() || runOnePrefetch())
                {
                    continue;
                }
                if (!snipQ_->wait_dequeue_timed(request, std::chrono::milliseconds(100)))
                {
                    continue;
                }
            }
            serving = true;
            const std::string &snippetText = request.text;

            LOG_DEBUG("Processing user snippet '{}'\n", snippetText);
            const auto started = std::chrono::steady_clock::now();
            const auto elapsedMs = [&started]
            {
                return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                    .count();
            };

            auto publish = [this, &snippetText](std::shared_ptr<const SnippetInfo> computed)
            {
                served_ = computed;
                servedLookup_ = snippetText;
                std::string dropped;
                while (resultsQ_->try_dequeue(dropped))
                {
                }
                resultsQ_->try_enqueue(snippetText);
                {
                    std::lock_guard<std::mutex> lock(infoMutex_);
                    info_ = std::move(computed);
                }
                isLoading_.store(false, std::memory_order_release);
            };

            // ── From the pool: built ahead of the hover, or on an earlier one.
            // The whole card at once, examples included - there is no second
            // pass to wait for. ──
            if (auto pooled = poolFind(snippetText, shouldFetchExamples()))
            {
                publish(std::move(pooled));
                LOG_INFO("Card '{}': from the pool, {} ms\n", snippetText, elapsedMs());
                if (lookupLog_ && snipQ_->peek() == nullptr && !shouldStop_)
                {
                    lookupLog_->record(snippetText, request.context);
                }
                publishStats(snippetText);
                continue;
            }

            // ── Fast pass: readings + meanings only. The card must open in
            // milliseconds; example sentences are fetched afterwards. ──
            std::shared_ptr<const SnippetInfo> fast;
            {
                Kaiwa::Metrics::SqlRequestScope requestMetrics("card-fast");
                Kaiwa::Metrics::SqlLock lock(searchMutex_);
                fast = std::make_shared<const SnippetInfo>(buildInfoCore(snippetText, false));
            }
            publish(fast);
            LOG_INFO("Card '{}': built, {} ms to first view\n", snippetText, elapsedMs());

            // A meeting counts only when the user actually stayed on the card:
            // hover-triggered lookups include drive-by words the cursor crossed,
            // and those are superseded by the next word before this line runs.
            // record() additionally debounces same-word repeats (#368).
            if (lookupLog_ && snipQ_->peek() == nullptr && !shouldStop_)
            {
                lookupLog_->record(snippetText, request.context);
            }
            publishStats(snippetText);

            // ── Slow pass: examples — skipped when a newer hover already queued
            // another word (the user has moved on). ──
            //
            // Checking only before the pass was not enough. Once started it ran to
            // completion, so a hover arriving a moment later waited for every
            // remaining entry — twelve seconds, in the #336 report, for a word
            // whose own lookup was a single direct hit. The pass now polls between
            // entries and drops what nobody is waiting for any more.
            //
            // Only this thread dequeues, so once peek() is non-null it stays
            // non-null until we take it: the check cannot flap, and the existing
            // post-check below then correctly refuses to publish a partial build.
            const auto superseded = [this] { return shouldStop_ || snipQ_->peek() != nullptr; };
            if (!shouldFetchExamples())
            {
                // Complete as it stands: examples are switched off.
                poolStore(snippetText, fast, false);
            }
            else if (!superseded())
            {
                std::shared_ptr<const SnippetInfo> full;
                {
                    Kaiwa::Metrics::SqlRequestScope requestMetrics("card-examples");
                    Kaiwa::Metrics::SqlLock lock(searchMutex_);
                    // The details do not change with the examples.
                    full = std::make_shared<const SnippetInfo>(
                        buildInfoCore(snippetText, true, superseded, fast->details));
                }
                if (!superseded())
                {
                    publish(full);
                    // Only a card that ran to the end: an abandoned build is
                    // missing entries, and pooling it would serve that gap to
                    // every later hover.
                    poolStore(snippetText, std::move(full), true);
                }
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Card '{}': {} failed: {}\n", request.text, serving ? "the lookup" : "a prefetch", e.what());
            if (serving)
            {
                // What publish() does, with a card that found nothing: the
                // waiting UI stops waiting.
                std::string dropped;
                while (resultsQ_->try_dequeue(dropped))
                {
                }
                resultsQ_->try_enqueue(request.text);
                {
                    std::lock_guard<std::mutex> lock(infoMutex_);
                    info_ = std::make_shared<const SnippetInfo>();
                }
                isLoading_.store(false, std::memory_order_release);
            }
        }
    }
    LOG_DEBUG("Snippet processor thread stopped\n");
}

std::shared_ptr<const SnippetInfo> SnippetProcessor::snapshot() const
{
    RECORD_CALL();
    std::lock_guard<std::mutex> lock(infoMutex_);
    return info_;
}

bool SnippetProcessor::addSnippet(const std::string &text, const std::string &context)
{
    RECORD_CALL();
    // Every lookup comes through here - a capture, the strip, a copied
    // text, a related word - so this is where text with no Japanese in it
    // stops: the dictionary has nothing for "(ANA) (", and its card only
    // said so over the one being read (field report, 2026-09-24).
    if (!PopupText::hasJapanese(text))
    {
        LOG_DEBUG("Snippet: not looked up, no Japanese in it: '{}'\n", text);
        return false;
    }
    // The card goes blank and "loading" BEFORE the request is queued. It
    // used to be the other way round, and a card from the pool is published
    // in no time at all: the worker could publish it between the two, and
    // this reset then wiped it, leaving a card blank and loading for good
    // (the Linux CI runner, 2026-09-27: "Card '世界': from the pool, 0 ms",
    // then no words for 30 s).
    std::string discarded;
    while (resultsQ_->try_dequeue(discarded))
    {
    }
    std::shared_ptr<const SnippetInfo> previous;
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        previous = std::exchange(info_, std::make_shared<const SnippetInfo>());
    }
    isLoading_.store(true, std::memory_order_release);
    if (!snipQ_->try_enqueue(SnippetRequest{text, context}))
    {
        // Nothing was asked: the card the learner had stays.
        {
            std::lock_guard<std::mutex> lock(infoMutex_);
            info_ = std::move(previous);
        }
        isLoading_.store(false, std::memory_order_release);
        return false;
    }
    processedSnippet_ = text;
    return true;
}

bool SnippetProcessor::addSnippet(const std::wstring &text, const std::string &context)
{
    return addSnippet(wstring_to_utf8(text), context);
}

std::shared_ptr<const SnippetInfo> SnippetProcessor::poolFind(const std::string &lookup, bool needExamples)
{
    RECORD_CALL();
    std::lock_guard<std::mutex> lock(poolMutex_);
    const auto hit = pool_.find(lookup);
    if (hit == pool_.end())
    {
        return nullptr;
    }
    if (needExamples && !hit->second.first.withExamples)
    {
        return nullptr;
    }
    poolOrder_.splice(poolOrder_.begin(), poolOrder_, hit->second.second);
    return hit->second.first.info;
}

void SnippetProcessor::poolStore(const std::string &lookup, std::shared_ptr<const SnippetInfo> info, bool withExamples)
{
    RECORD_CALL();
    std::lock_guard<std::mutex> lock(poolMutex_);
    if (const auto existing = pool_.find(lookup); existing != pool_.end())
    {
        existing->second.first = PooledCard{std::move(info), withExamples};
        poolOrder_.splice(poolOrder_.begin(), poolOrder_, existing->second.second);
        return;
    }
    poolOrder_.push_front(lookup);
    pool_.emplace(lookup, std::make_pair(PooledCard{std::move(info), withExamples}, poolOrder_.begin()));
    while (pool_.size() > kPoolCapacity)
    {
        pool_.erase(poolOrder_.back());
        poolOrder_.pop_back();
    }
}

void SnippetProcessor::clearPool()
{
    RECORD_CALL();
    std::lock_guard<std::mutex> lock(poolMutex_);
    pool_.clear();
    poolOrder_.clear();
}

void SnippetProcessor::prefetch(std::vector<std::string> lookups)
{
    RECORD_CALL();
    std::lock_guard<std::mutex> lock(prefetchMutex_);
    prefetch_.assign(std::make_move_iterator(lookups.begin()), std::make_move_iterator(lookups.end()));
    LOG_DEBUG("Prefetch: {} lookup(s) queued\n", prefetch_.size());
}

bool SnippetProcessor::runExampleWords()
{
    RECORD_CALL();
    if (!exampleWordsWanted_.exchange(false, std::memory_order_acq_rel))
    {
        return false;
    }
    // Only the card the worker published last: anything else on screen is
    // a card it no longer stands behind.
    const std::shared_ptr<const SnippetInfo> shown = snapshot();
    if (!shown || shown != served_ || !shown->exampleWordsPending())
    {
        return false;
    }
    const auto started = std::chrono::steady_clock::now();
    auto described = std::make_shared<SnippetInfo>(*shown);
    // A lookup waiting is a reader who moved on; the page asks again while
    // it stays open.
    const auto superseded = [this] { return shouldStop_ || snipQ_->peek() != nullptr; };
    bool done = false;
    {
        Kaiwa::Metrics::SqlRequestScope requestMetrics("example-words");
        Kaiwa::Metrics::SqlLock lock(searchMutex_);
        done = describeExampleWords(*search_, *described, superseded);
    }
    if (!done)
    {
        return true;
    }
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        if (info_ != shown)
        {
            return true;
        }
        info_ = described;
    }
    served_ = described;
    poolStore(servedLookup_, described, true);
    LOG_INFO("Card '{}': example words, {} ms\n", servedLookup_,
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    return true;
}

bool SnippetProcessor::runOnePrefetch()
{
    RECORD_CALL();
    std::string lookup;
    {
        std::lock_guard<std::mutex> lock(prefetchMutex_);
        if (prefetch_.empty())
        {
            return false;
        }
        lookup = std::move(prefetch_.front());
        prefetch_.pop_front();
    }
    if (!search_)
    {
        return false; // the corpus is not open yet; nothing to build against
    }

    const bool withExamples = shouldFetchExamples();
    if (poolFind(lookup, withExamples))
    {
        return true; // built already - hovered, or in an earlier capture
    }

    // Step aside for a real lookup, and for anybody else who wants the
    // search - the render thread must not wait on a guess.
    const auto yield = [this]
    { return shouldStop_ || snipQ_->peek() != nullptr || searchWaiters_.load(std::memory_order_acquire) > 0; };
    const auto requeue = [this, &lookup]
    {
        std::lock_guard<std::mutex> lock(prefetchMutex_);
        prefetch_.push_front(std::move(lookup));
    };
    if (yield())
    {
        requeue();
        return false;
    }

    const auto started = std::chrono::steady_clock::now();
    std::shared_ptr<const SnippetInfo> card;
    {
        Kaiwa::Metrics::SqlRequestScope requestMetrics("card-prefetch");
        Kaiwa::Metrics::SqlLock lock(searchMutex_);
        card = std::make_shared<const SnippetInfo>(buildInfoCore(lookup, withExamples, yield));
    }
    if (yield())
    {
        // Interrupted part-way, so the card may be short of entries. Put
        // the word back rather than pool half an answer.
        requeue();
        return false;
    }
    poolStore(lookup, std::move(card), withExamples);
    LOG_DEBUG(
        "Prefetch: '{}' ready in {} ms\n", lookup,
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count());
    return true;
}

void SnippetProcessor::clearSnippet()
{
    RECORD_CALL();
    LOG_DEBUG("Clearing snippet\n");
    processedSnippet_.clear();
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        info_ = std::make_shared<const SnippetInfo>();
    }
    isLoading_.store(false, std::memory_order_release);
}

std::string SnippetProcessor::getNextWordSnippet()
{
    RECORD_CALL();
    auto *item = resultsQ_->peek();
    if (!item)
    {
        return processedSnippet_;
    }
    std::string normilizdSnippet;
    resultsQ_->try_dequeue(normilizdSnippet);
    LOG_DEBUG("Dequeued snippet: {}\n", normilizdSnippet);
    processedSnippet_ = normilizdSnippet;
    return processedSnippet_;
}

SnippetInfo SnippetProcessor::buildInfoForSnippet(const std::string &snippetText)
{
    return buildInfoCore(snippetText, fetchExamples_.load(std::memory_order_acquire));
}

SnippetInfo SnippetProcessor::buildInfoCore(const std::string &snippetText, bool includeExamples,
                                            const std::function<bool()> &abandon,
                                            std::shared_ptr<const CardDetails> details)
{
    RECORD_CALL();
    if (!search_)
    {
        LOG_DEBUG("DictSearch not available for snippet '{}'\n", snippetText);
        return {};
    }
    SnippetInfo info = buildSnippetCard(*search_, snippetText, includeExamples, abandon);
    if (details)
    {
        info.details = std::move(details);
        return info;
    }
    DetailsBuilder builder;
    {
        std::lock_guard lock(detailsBuilderMutex_);
        builder = detailsBuilder_;
    }
    if (builder)
    {
        // A card without its details still has its entries.
        try
        {
            info.details = builder(*search_, snippetText, info);
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("Card '{}': no details: {}\n", snippetText, e.what());
        }
    }
    return info;
}

void SnippetProcessor::setDetailsBuilder(DetailsBuilder builder)
{
    RECORD_CALL();
    std::lock_guard lock(detailsBuilderMutex_);
    detailsBuilder_ = std::move(builder);
}

void SnippetProcessor::publishStats(const std::string &lookup)
{
    RECORD_CALL();
    if (!lookupLog_)
    {
        return;
    }
    const Notes::LookupStats stats = lookupLog_->stats(lookup);
    std::lock_guard lock(infoMutex_);
    statsFor_ = lookup;
    stats_ = stats;
}

std::optional<Notes::LookupStats> SnippetProcessor::lookupStats(const std::string &snippet) const
{
    RECORD_CALL();
    std::lock_guard lock(infoMutex_);
    if (statsFor_ != snippet)
    {
        return std::nullopt;
    }
    return stats_;
}

bool isKanaOnly(const std::string &utf8)
{
    RECORD_CALL();
    const auto cps = UnicodeConvert::detail::utf8ToUtf32(utf8);
    if (cps.empty())
    {
        return false;
    }
    // isJKatakana covers 0x30a0-0x30ff, which is where ー and ヽヾ live;
    // isJHiragana covers 0x3040-0x309f and so takes ゝゞ. Between them there
    // is nothing else a kana-written word can contain.
    return std::all_of(cps.begin(), cps.end(),
                       [](const char32_t cp) { return KanaProc::isJHiragana(cp) || KanaProc::isJKatakana(cp); });
}

bool isKanaWritten(const std::vector<std::string> &kanjiForms, const std::vector<std::string> &miscTags)
{
    RECORD_CALL();
    if (kanjiForms.empty())
    {
        return true;
    }
    // JMdict's own words, as the corpus stores them - the MISC table holds
    // the expanded description rather than the "uk" abbreviation.
    static constexpr const char kUsuallyKana[] = "word usually written using kana alone";
    return std::find(miscTags.begin(), miscTags.end(), kUsuallyKana) != miscTags.end();
}

SnippetInfo buildSnippetCard(Search::DictSearch &search, const std::string &snippetText, bool includeExamples,
                             const std::function<bool()> &abandon)
{
    RECORD_CALL();
    SnippetInfo newInfo;
    newInfo.clear();

    if (!search.jmdict)
    {
        LOG_DEBUG("DictSearch/JMDICT not available for snippet '{}'\n", snippetText);
        return newInfo;
    }

    // ── Step 1: the snippet as words, so each word is looked up independently ──
    // The words the overlay shows (Segmenter::words): a hovered word comes
    // back whole, and a whole line (Enter) in the words it was shown in.
    const std::vector<Tokenizer::Token> tokens = Segmenter::words(snippetText, search);
    LOG_DEBUG("Snippet '{}' tokenised into {} token(s)\n", snippetText, tokens.size());

    // Candidate entries, with enough context to rank them (#337).
    //
    // This used to be a flat set of ids, which made every match equal and the
    // total unbounded. Hovering しています was the case that showed why: it
    // segments into し|て|い|ます, none of which the tokenizer can resolve to
    // a single entry, so each fell through to the stemmer and expanded into
    // する/しる/す/る/てる/つ… Union the kanji and reading matches for all of
    // those and the card was asked to build 238 entries, each with its own
    // gloss, kanji, reading and example-sentence queries. It spent 92 seconds
    // on "Looking up...".
    //
    // Two things fix that. Rank, so the entries a reader actually wants
    // survive; and cap, so a common kana cannot cost unbounded work.
    enum class MatchRank
    {
        /// The verb or adjective the books say the span is a form of, when
        /// the span is also an entry of its own (読める -> 読む; spec 030
        /// T045). The span's own entry follows it.
        BookLemma = 0,
        /// The WHOLE hovered span is this entry, as written or through its
        /// own stem. Above everything found inside it: the reader pointed at
        /// 食べて, and 食 is a different word that happens to start it.
        WholeSpan,
        /// The stemmer's own pick among the span's plain forms: 行く for
        /// 行った, chosen by UniDic frequency (#322).
        WholeSpanBest,
        /// The span's other plain forms (行う for 行った), after the pick.
        WholeSpanStem,
        DirectHit,    ///< The tokenizer resolved this token to this entry.
        ExactSurface, ///< The entry is spelled/read exactly as written.
        StemDerived,  ///< Reached by deinflecting or stemming the token.
        CompoundPart, ///< A part of the compound, as UniDic cuts it (自動 of 自動販売機; spec 032 T051).
    };

    struct Candidate
    {
        MatchRank rank = MatchRank::WholeSpan;
        std::size_t tokenIndex = 0; ///< Left-to-right, so earlier words win ties.
        uint32_t id = 0;
        std::string surface;
        /// JMdict priority score for (entry, surface-as-written); the
        /// frequency signal that orders homographs (#337 follow-up).
        uint32_t priority = 0;
        /// The dictionary writes this entry in kana. Only ever asked when
        /// the looked-up word is itself kana, because that is the only time
        /// it changes anything and it costs two queries per candidate.
        bool kanaWritten = false;
    };

    // The reader is looking at kana, so the words WRITTEN in kana are the
    // ones they are likely to mean. Decided once, for the whole card.
    const bool queryIsKana = isKanaOnly(snippetText);

    // A hovered word has a handful of real senses; 238 was never a display
    // anyone could read. This is generous enough that the cap is invisible on
    // ordinary words and only bites on the pathological ones.
    constexpr std::size_t kMaxCardEntries = 32;

    std::vector<Candidate> candidatesFound;
    std::set<uint32_t> seenIds;
    const auto remember = [&](MatchRank rank, std::size_t tokenIndex, uint32_t id, const std::string &surface)
    {
        // First writer wins, and because tokens are visited left to right the
        // first writer is the earlier word — the one the reader is looking at
        // (#289 §3 needs the surface to draw ruby over the right characters).
        if (seenIds.insert(id).second)
        {
            const uint32_t priority = search.jmdict->priority_score_by_id(id, surface);
            // relevantInfo_by_id is the public name for JMdict's MISC rows,
            // which is where the usually-kana tag lives.
            const bool kanaWritten =
                queryIsKana && isKanaWritten(search.jmdict->kanji_by_id(id), search.jmdict->relevantInfo_by_id(id));
            candidatesFound.push_back(Candidate{rank, tokenIndex, id, surface, priority, kanaWritten});
        }
    };

    // ── The whole span first (field report, 2026-09-06) ──────────────────
    //
    // `scanPrefix` chose this span because it IS a word - exactly, or by
    // deinflecting to a validated one. Tokenizing it again can only take that
    // apart: max-match reads 食べて as 食 + べ + て, all three of which are
    // real entries, and the earliest one then led the card. Asking about the
    // span itself costs two index lookups and one stem on the rare snippet
    // the tokenizer split.
    // Deliberately NOT gated on "the tokenizer split it". The first version
    // was, and it did nothing: with UniDic present the tokenizer can return
    // 食べて as ONE token that it has already resolved to 食, which takes the
    // direct-hit path and never reaches the stemmer fallback either. Whether
    // the span was split or mis-resolved, the answer is the same - ask about
    // the span itself - and the cost is two index lookups plus one stem on a
    // path that already runs a stemmer per token.
    if (!snippetText.empty())
    {
        const auto rememberWhole = [&](MatchRank rank, const std::string &term)
        {
            // Kana query: ask the reading index first, because for a kana
            // word that is the index the word is actually written in. The
            // kanji index still answers - JMdict keeps kana in a few keb
            // cells - but it is the secondary question, and first writer
            // wins in remember().
            if (queryIsKana)
            {
                for (const uint32_t id : search.jmdict->id_by_reading(term))
                {
                    remember(rank, 0, id, snippetText);
                }
            }
            for (const uint32_t id : search.jmdict->id_by_kanji(term))
            {
                remember(rank, 0, id, snippetText);
            }
            if (!queryIsKana)
            {
                for (const uint32_t id : search.jmdict->id_by_reading(term))
                {
                    remember(rank, 0, id, snippetText);
                }
            }
        };

        // Its own dictionary form, which is what the scanner validated. The
        // stem is only asked for when the span is short enough to be a word:
        // a whole recognised line reaches this function too (Enter looks the
        // line up), and stemming a sentence would be a guess.
        constexpr std::size_t kMaxSpanCodepoints = 16; // matches the scanner's window
        const bool wordSized = UnicodeConvert::detail::utf8ToUtf32(snippetText).size() <= kMaxSpanCodepoints;
        Grammar::Stemmer spanStemmer;
        if (wordSized)
        {
            spanStemmer.setWord(snippetText);
            if (const std::string book = spanStemmer.bookLemma(); !book.empty() && book != snippetText)
            {
                rememberWhole(MatchRank::BookLemma, book);
            }
        }

        rememberWhole(MatchRank::WholeSpan, snippetText);

        if (wordSized)
        {
            // bestPlainForm() is the one that answers here, and the first
            // version of this fix used the wrong two: measured on 食べて,
            // getStemmed() and allPlainForms() give nothing (0 forms) while
            // bestPlainForm() gives 食べる. It is also the same answer the
            // scanner already validated the span with.
            const std::string best = spanStemmer.bestPlainForm();
            if (!best.empty() && best != snippetText)
            {
                rememberWhole(MatchRank::WholeSpanBest, best);
            }
            const std::string stemmed = spanStemmer.getStemmed();
            if (!stemmed.empty() && stemmed != snippetText && stemmed != best)
            {
                rememberWhole(MatchRank::WholeSpanStem, stemmed);
            }
            for (const auto &alt : spanStemmer.allPlainForms())
            {
                if (!alt.empty() && alt != snippetText && alt != stemmed)
                {
                    rememberWhole(MatchRank::WholeSpanStem, alt);
                }
            }
        }
    }

    // ── A construction is grammar, not words (field report, 2026-09-29) ──
    //
    // Pointing into ～てからでなければ looks up that text, and no dictionary
    // has it. Taken apart it is て|から|で|なければ, and the first piece, て,
    // led the card as 手 "hand". When the whole text is one construction and
    // nothing answered for it whole, the card has no entry and says what the
    // construction means instead (word_info_window.cc).
    if (candidatesFound.empty() && !snippetText.empty())
    {
        const Grammar::ConstructionFinder finder; // not thread-safe: one per call, like the stemmer above
        const auto matches = finder.find(snippetText);
        if (std::any_of(matches.begin(), matches.end(),
                        [&](const Grammar::ConstructionMatch &m) { return m.surface == snippetText; }))
        {
            LOG_DEBUG("Snippet '{}' is a construction; no word entries\n", snippetText);
            newInfo.ok = true;
            return newInfo;
        }
    }

    for (std::size_t tokenIndex = 0; tokenIndex < tokens.size(); ++tokenIndex)
    {
        const Tokenizer::Token &tok = tokens[tokenIndex];

        // ── Direct JMDict hit (tokenizer already resolved the id) ──
        if (tok.known && tok.dict_id.has_value())
        {
            LOG_DEBUG("  Token '{}' → JMDict id={}\n", tok.text, *tok.dict_id);
            remember(MatchRank::DirectHit, tokenIndex, *tok.dict_id, tok.text);
            continue;
        }

        // ── Token marked known by morph-recheck (no dict_id) or truly unknown ──
        // Try JMDict lookup by surface; for inflected/unknown forms also try stems.
        std::vector<std::string> candidates;
        candidates.push_back(tok.text);

        if (!tok.known || !tok.dict_id.has_value())
        {
            // Stemmer fallback for inflected/OOV tokens. Adjectives too: the
            // Lua rules cover 高く/高くて/高かった/高くない and な-adjectives,
            // so the card's own suffix table went (GRAMMAR-CPP-SWEEP
            // 2026-09-29, finding 2).
            Grammar::Stemmer stemmer;
            stemmer.setWord(tok.text);
            const std::string stemmed = stemmer.getStemmed();
            if (!stemmed.empty() && stemmed != tok.text)
            {
                candidates.push_back(stemmed);
            }
            for (const auto &alt : stemmer.allPlainForms())
            {
                if (!alt.empty() && alt != tok.text && alt != stemmed)
                {
                    candidates.push_back(alt);
                }
            }
        }

        for (const auto &term : candidates)
        {
            auto kanji_ids = search.jmdict->id_by_kanji(term);
            auto reading_ids = search.jmdict->id_by_reading(term);
            if (!kanji_ids.empty() || !reading_ids.empty())
            {
                LOG_DEBUG("  Token '{}' candidate '{}' → {} kanji, {} reading matches\n", tok.text, term,
                          kanji_ids.size(), reading_ids.size());
            }
            // An entry spelled exactly as the token is written outranks one
            // reached by stemming: 高く -> 高い is a guess about grammar,
            // 高く -> 高く is not.
            const MatchRank rank = (term == tok.text) ? MatchRank::ExactSurface : MatchRank::StemDerived;
            // Readings first for a kana query, same reason as rememberWhole.
            const auto &first = queryIsKana ? reading_ids : kanji_ids;
            const auto &second = queryIsKana ? kanji_ids : reading_ids;
            for (uint32_t id : first)
            {
                remember(rank, tokenIndex, id, tok.text);
            }
            for (uint32_t id : second)
            {
                remember(rank, tokenIndex, id, tok.text);
            }
        }
    }

    // ── A compound's parts, after it (spec 032 T051) ──
    //
    // The scan reads 自動販売機 as one word, and that is the word the card
    // leads with; but a learner meeting it is often after 販売. When the
    // span is one word that UniDic cuts into several, each part with an
    // entry follows everything else, in its order in the word.
    if (tokens.size() == 1 && tokens.front().known)
    {
        const std::vector<Tokenizer::Token> pieces = Segmenter::parts(snippetText, search);
        for (std::size_t i = 0; i < pieces.size(); ++i)
        {
            if (pieces[i].known && pieces[i].dict_id.has_value())
            {
                remember(MatchRank::CompoundPart, tokens.size() + i, *pieces[i].dict_id, pieces[i].text);
            }
        }
    }

    // Rank, then frequency, then cap. DirectHit and ExactSurface compare
    // as ONE tier: for kana homographs the tokenizer's id pick among
    // same-surface entries is essentially arbitrary (lowest id), and とき
    // led with 斎 (an obscure Buddhist meal) over 時 because of it. Within
    // the tier, JMdict's own priority tags order the homographs — the
    // frequency dictionary was in the corpus all along. The tokenizer's
    // pick and the id return only as final tiebreaks for determinism.
    // Four tiers now. The whole span outranks its own pieces; within the
    // per-token tier, DirectHit and ExactSurface still compare as one (the
    // とき/斎 case below); stem-derived stays last. The whole span as
    // written and the stemmer's pick for it compare by frequency; the
    // stemmer's other plain forms come after them. They used to share the
    // first tier, and frequency then put 行う over the stemmer's 行く for
    // 行った, and 向く over 向いている (GRAMMAR-CPP-SWEEP 2026-09-29, found by
    // tst_lemma_parity).
    // The book's lemma is a tier of its own, ahead of them all (T045):
    // sharing the first tier, frequency would let the span's own entry win
    // it back.
    const auto tierOf = [](MatchRank r)
    {
        if (r == MatchRank::BookLemma)
        {
            return 0;
        }
        if (r == MatchRank::WholeSpan || r == MatchRank::WholeSpanBest)
        {
            return 1;
        }
        if (r == MatchRank::WholeSpanStem)
        {
            return 2;
        }
        if (r == MatchRank::CompoundPart)
        {
            return 5;
        }
        return r == MatchRank::StemDerived ? 4 : 3;
    };
    // Frequency, with the kana-written entries favoured when the reader is
    // looking at kana. Added to the frequency rather than compared ahead of
    // it: see kKanaWritingBonus for why "kana first" as an absolute rule
    // answers 鴇 for とき.
    const auto scoreOf = [](const Candidate &c) { return c.priority + (c.kanaWritten ? kKanaWritingBonus : 0); };
    std::stable_sort(candidatesFound.begin(), candidatesFound.end(),
                     [&tierOf, &scoreOf](const Candidate &a, const Candidate &b)
                     {
                         if (tierOf(a.rank) != tierOf(b.rank))
                         {
                             return tierOf(a.rank) < tierOf(b.rank);
                         }
                         if (a.tokenIndex != b.tokenIndex)
                         {
                             return a.tokenIndex < b.tokenIndex;
                         }
                         if (scoreOf(a) != scoreOf(b))
                         {
                             return scoreOf(a) > scoreOf(b);
                         }
                         if (a.kanaWritten != b.kanaWritten)
                         {
                             return a.kanaWritten;
                         }
                         if (a.rank != b.rank)
                         {
                             return a.rank < b.rank;
                         }
                         return a.id < b.id;
                     });

    if (candidatesFound.size() > kMaxCardEntries)
    {
        // Say so rather than silently showing part of the answer.
        LOG_INFO("Snippet '{}' matched {} entries; showing the {} best-ranked\n", snippetText, candidatesFound.size(),
                 kMaxCardEntries);
        candidatesFound.resize(kMaxCardEntries);
    }

    for (const auto &candidate : candidatesFound)
    {
        // Between entries, not inside one: a half-built WordInfo is not worth
        // the extra checks, and one entry is now milliseconds (#336).
        if (abandon && abandon())
        {
            LOG_DEBUG("Snippet '{}' abandoned: a newer lookup is waiting\n", snippetText);
            break;
        }

        LOG_DEBUG("  Adding WordInfo id={} surface='{}'\n", candidate.id, candidate.surface);
        newInfo.addWordInfo(WordInfo(candidate.id, includeExamples, candidate.surface));
    }
    newInfo.ok = true;
    return newInfo;
}

std::string SnippetProcessor::wstring_to_utf8(const std::wstring &str)
{
    RECORD_CALL();
    if (str.empty())
    {
        return std::string();
    }

    return UnicodeConvert::toUTF8(str);
}

/// The bytes of @p utf8 between two codepoint offsets.
static std::string utf8Between(const std::string &utf8, std::size_t fromCp, std::size_t toCp)
{
    RECORD_CALL();
    std::size_t cp = 0;
    std::size_t from = utf8.size();
    std::size_t to = from;
    for (std::size_t i = 0; i < utf8.size(); ++i)
    {
        if ((static_cast<uint8_t>(utf8[i]) & 0xC0) == 0x80)
        {
            continue;
        }
        if (cp == fromCp)
        {
            from = i;
        }
        if (cp == toCp)
        {
            to = i;
            break;
        }
        ++cp;
    }
    return from < to ? utf8.substr(from, to - from) : std::string();
}

/// The sentence cut into words, each with what the dictionary says of it,
/// so the card can colour and explain it the way the popups do a captured
/// line: in the same words (Segmenter::words). Text no word took is kept as
/// plain runs, so the sentence on the card is the sentence in the corpus.
static std::vector<ExampleToken> describeSentenceWords(Search::DictSearch &search, const std::string &sentence)
{
    RECORD_CALL();
    std::vector<ExampleToken> words;
    if (!search.jmdict)
    {
        return words;
    }
    std::size_t covered = 0;
    for (const auto &token : Segmenter::words(sentence, search))
    {
        if (token.start > covered)
        {
            ExampleToken gap;
            gap.text = utf8Between(sentence, covered, token.start);
            if (!gap.text.empty())
            {
                words.push_back(std::move(gap));
            }
        }
        covered = (std::max)(covered, token.end);
        ExampleToken word;
        word.text = token.text;
        if (token.known && token.dict_id && PopupText::hasJapanese(token.text))
        {
            const uint32_t id = *token.dict_id;
            const auto forms = search.jmdict->kanji_by_id(id);
            const auto readings = search.jmdict->reading_by_id(id);
            const auto glosses = search.jmdict->gloss_by_id(id);
            word.reading = readings.empty() ? std::string() : readings.front();
            word.word = forms.empty() ? word.reading : forms.front();
            word.meaning = glosses.empty() ? std::string() : glosses.front();
            word.lookup = !word.word.empty();
        }
        words.push_back(std::move(word));
    }
    if (!words.empty())
    {
        ExampleToken tail;
        tail.text = utf8Between(sentence, covered, static_cast<std::size_t>(-1));
        if (!tail.text.empty())
        {
            words.push_back(std::move(tail));
        }
    }
    // Which words count toward the learner's known share (spec 032 T060).
    std::vector<Nihongo::SentenceSearch::Word> asked;
    asked.reserve(words.size());
    for (const auto &word : words)
    {
        asked.push_back({word.lookup ? word.word : word.text, word.reading, word.lookup});
    }
    const auto counted = Nihongo::SentenceSearch::counted(asked);
    for (std::size_t i = 0; i < words.size() && i < counted.size(); ++i)
    {
        words[i].counted = words[i].lookup && counted[i];
    }
    return words;
}

bool describeExampleWords(Search::DictSearch &search, SnippetInfo &info, const std::function<bool()> &abandon)
{
    RECORD_CALL();
    for (auto &word : info.getWords())
    {
        for (auto &example : word.getExamples())
        {
            if (abandon && abandon())
            {
                return false;
            }
            if (example.tokens.empty())
            {
                example.tokens = describeSentenceWords(search, example.japanese);
            }
        }
    }
    info.setExampleWordsDone();
    return true;
}

WordInfo::WordInfo(uint32_t id, bool includeExamples, std::string surface) : surface_(std::move(surface))
{
    RECORD_CALL();
    id_ = id;
    // Reached only from buildInfoCore, which already holds searchMutex_.
    // lockSearch() here would deadlock on a non-recursive mutex (#328).
    auto *search = SnippetProcessor::get().getSearchUnlocked();
    if (!search)
    {
        LOG_DEBUG("DictSearch not available when building WordInfo for id {}\n", id);
        return;
    }

    auto glosses = search->jmdict->gloss_by_id(id);
    addMeaning(glosses);

    auto kanji = search->jmdict->kanji_by_id(id);
    addKanji(kanji);

    auto readings = search->jmdict->reading_by_id(id);
    addReading(readings);

    if (!includeExamples || !search->example)
    {
        return;
    }

    constexpr std::size_t kMaxExamples = 5;
    std::set<uint32_t> exampleIds;
    constexpr std::size_t kFetchLimitMultiplier = 6;
    const std::size_t queryLimit = kMaxExamples * kFetchLimitMultiplier;
    for (const auto &writing : kanji_)
    {
        auto ids = search->example->examples_for_plain_form(writing, queryLimit);
        exampleIds.insert(ids.begin(), ids.end());
    }

    for (const auto &reading : readings_)
    {
        auto ids = search->example->examples_for_reading(reading, queryLimit);
        exampleIds.insert(ids.begin(), ids.end());
    }

    LOG_DEBUG("Collected {} candidate example IDs for word {}\n", exampleIds.size(), id_);

    size_t addedExamples = 0;
    for (uint32_t exampleId : exampleIds)
    {
        if (addedExamples >= kMaxExamples)
        {
            break;
        }

        auto sentence = search->example->tatoeba_example(exampleId);
        if (sentence.empty())
        {
            continue;
        }

        ExampleSentence example;
        example.japanese = trimTrailingWhitespaceCopy(sentence);
        auto translations = search->example->tatoeba_translation_eng(exampleId);
        if (!translations.empty())
        {
            example.translation = trimTrailingWhitespaceCopy(translations.front());
        }
        addExample(std::move(example));
        ++addedExamples;
    }
}
