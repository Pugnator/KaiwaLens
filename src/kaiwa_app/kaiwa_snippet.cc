#include "kaiwa_snippet.hpp"
#include "lookup_log.hpp"
#include "nihongo/unicode_convert.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#include "nihongo/tokenizer_factory.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"
#include "logger/log.hpp"
#include <algorithm>
#include <map>
#include <set>
#include <cstddef>
#include <mutex>
#include <utility>
#include <vector>
#include "metrics/profiler.hpp"

SnippetProcessor::SnippetProcessor() : shouldStop_(false), isLoading_(false), fetchExamples_(true)
{
    RECORD_CALL();
    const int maxSnippets = 3;
    snipQ_.reset(new BlockingReaderWriterQueue<SnippetRequest>(maxSnippets));
    resultsQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    workerThread_ = std::thread(&SnippetProcessor::workerThread, this);
    // info_ is default-initialised to an empty shared SnippetInfo.
}

SnippetProcessor::~SnippetProcessor()
{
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
    search_.reset(new Search::DictSearch());
    LOG_DEBUG("DictSearch initialised on worker thread\n");
    // The lookup history opens the user database — also worker-side, so the
    // GUI never waits on it (#368).
    lookupLog_ = std::make_unique<Notes::LookupLog>();

    // Pre-warm the tokenizer surface index (#268) so its one-time build
    // (~0.5 s bulk load) happens here instead of on the first capture.
    if (search_->jmdict)
    {
        std::lock_guard<std::mutex> lock(searchMutex_);
        Tokenizer::JMDictTokenizerDict warmup(search_->jmdict.get());
        warmup.contains(U"の");
    }

    SnippetRequest request;
    while (!shouldStop_)
    {
        // Blocking dequeue: wakes immediately on enqueue; the timeout only
        // exists so shouldStop_ is observed promptly.
        if (!snipQ_->wait_dequeue_timed(request, std::chrono::milliseconds(200)))
        {
            continue;
        }
        const std::string &snippetText = request.text;

        LOG_DEBUG("Processing user snippet '{}'\n", snippetText);

        auto publish = [this, &snippetText](SnippetInfo &&computedInfo)
        {
            std::string dropped;
            while (resultsQ_->try_dequeue(dropped))
            {
            }
            resultsQ_->try_enqueue(snippetText);
            {
                std::lock_guard<std::mutex> lock(infoMutex_);
                info_ = std::make_shared<const SnippetInfo>(std::move(computedInfo));
            }
            isLoading_.store(false, std::memory_order_release);
        };

        // ── Fast pass: readings + meanings only. The card must open in
        // milliseconds; example sentences are fetched afterwards. ──
        {
            std::lock_guard<std::mutex> lock(searchMutex_);
            publish(buildInfoCore(snippetText, false));
        }

        // A meeting counts only when the user actually stayed on the card:
        // hover-triggered lookups include drive-by words the cursor crossed,
        // and those are superseded by the next word before this line runs.
        // record() additionally debounces same-word repeats (#368).
        if (lookupLog_ && snipQ_->peek() == nullptr && !shouldStop_)
        {
            lookupLog_->record(snippetText, request.context);
        }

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
        if (shouldFetchExamples() && !superseded())
        {
            std::lock_guard<std::mutex> lock(searchMutex_);
            SnippetInfo withExamples = buildInfoCore(snippetText, true, superseded);
            if (!superseded())
            {
                publish(std::move(withExamples));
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
    if (!snipQ_->try_enqueue(SnippetRequest{text, context}))
    {
        return false;
    }
    std::string discarded;
    while (resultsQ_->try_dequeue(discarded))
    {
    }

    processedSnippet_ = text;
    {
        std::lock_guard<std::mutex> lock(infoMutex_);
        info_ = std::make_shared<const SnippetInfo>();
    }
    isLoading_.store(true, std::memory_order_release);
    return true;
}

bool SnippetProcessor::addSnippet(const std::wstring &text, const std::string &context)
{
    return addSnippet(wstring_to_utf8(text), context);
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
                                            const std::function<bool()> &abandon)
{
    RECORD_CALL();
    if (!search_)
    {
        LOG_DEBUG("DictSearch not available for snippet '{}'\n", snippetText);
        return {};
    }
    return buildSnippetCard(*search_, snippetText, includeExamples, abandon);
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

    // ── Step 1: tokenize the snippet so each word is looked up independently ──
    Tokenizer::JMDictTokenizerDict tokDict(search.jmdict.get());
    Tokenizer::Options opts;
    opts.morph_recheck = search.unidict && !DictManagement::isUniDicEmpty();
    Grammar::UniDicLemmatizerSource morphSrc(search.unidict.get());
    // Engine chosen by the factory (#317). MeCab tokens carry the same
    // known/dict_id shape, so the stemmer-fallback flow below is unchanged.
    const auto tk = Tokenizer::makeTokenizer(tokDict, opts, opts.morph_recheck ? &morphSrc : nullptr);

    const std::vector<Tokenizer::Token> tokens = tk->tokenize(snippetText);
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
        /// The WHOLE hovered span is this entry, as written or through its
        /// own stem. Above everything found inside it: the reader pointed at
        /// 食べて, and 食 is a different word that happens to start it.
        WholeSpan = 0,
        WholeSpanStem,
        DirectHit,    ///< The tokenizer resolved this token to this entry.
        ExactSurface, ///< The entry is spelled/read exactly as written.
        StemDerived,  ///< Reached by deinflecting or stemming the token.
    };

    struct Candidate
    {
        MatchRank rank;
        std::size_t tokenIndex; ///< Left-to-right, so earlier words win ties.
        uint32_t id;
        std::string surface;
        /// JMdict priority score for (entry, surface-as-written); the
        /// frequency signal that orders homographs (#337 follow-up).
        uint32_t priority = 0;
    };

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
            candidatesFound.push_back(Candidate{rank, tokenIndex, id, surface, priority});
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
            for (const uint32_t id : search.jmdict->id_by_kanji(term))
            {
                remember(rank, 0, id, snippetText);
            }
            for (const uint32_t id : search.jmdict->id_by_reading(term))
            {
                remember(rank, 0, id, snippetText);
            }
        };

        rememberWhole(MatchRank::WholeSpan, snippetText);

        // Its own dictionary form, which is what the scanner validated. The
        // stem is only asked for when the span is short enough to be a word:
        // a whole recognised line reaches this function too (Enter looks the
        // line up), and stemming a sentence would be a guess.
        constexpr std::size_t kMaxSpanCodepoints = 16; // matches the scanner's window
        if (UnicodeConvert::detail::utf8ToUtf32(snippetText).size() <= kMaxSpanCodepoints)
        {
            Grammar::Stemmer spanStemmer;
            spanStemmer.setWord(snippetText);
            // bestPlainForm() is the one that answers here, and the first
            // version of this fix used the wrong two: measured on 食べて,
            // getStemmed() and allPlainForms() give nothing (0 forms) while
            // bestPlainForm() gives 食べる. It is also the same answer the
            // scanner already validated the span with.
            const std::string best = spanStemmer.bestPlainForm();
            if (!best.empty() && best != snippetText)
            {
                rememberWhole(MatchRank::WholeSpanStem, best);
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
            // Stemmer fallback for inflected/OOV tokens.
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

            // i-adjective suffix heuristic.
            static const std::pair<const char *, const char *> kIAdjSuffixes[] = {
                {"\xe3\x81\x8f\xe3\x81\xa6", "\xe3\x81\x84"},             // くて → い
                {"\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f", "\xe3\x81\x84"}, // かった → い
                {"\xe3\x81\x8f\xe3\x81\xaa\xe3\x81\x84", "\xe3\x81\x84"}, // くない → い
                {"\xe3\x81\x8f", "\xe3\x81\x84"}};                        // く → い
            for (const auto &[suf, repl] : kIAdjSuffixes)
            {
                std::string sufStr(suf);
                if (tok.text.size() > sufStr.size() &&
                    tok.text.compare(tok.text.size() - sufStr.size(), sufStr.size(), sufStr) == 0)
                {
                    std::string cand = tok.text.substr(0, tok.text.size() - sufStr.size()) + repl;
                    if (std::find(candidates.begin(), candidates.end(), cand) == candidates.end())
                    {
                        candidates.push_back(std::move(cand));
                    }
                    break;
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
            for (uint32_t id : kanji_ids)
            {
                remember(rank, tokenIndex, id, tok.text);
            }
            for (uint32_t id : reading_ids)
            {
                remember(rank, tokenIndex, id, tok.text);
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
    // Three tiers now. The whole span outranks its own pieces; within the
    // per-token tier, DirectHit and ExactSurface still compare as one (the
    // とき/斎 case below); stem-derived stays last.
    const auto tierOf = [](MatchRank r)
    {
        if (r == MatchRank::WholeSpan || r == MatchRank::WholeSpanStem)
        {
            return 0;
        }
        return r == MatchRank::StemDerived ? 2 : 1;
    };
    std::stable_sort(candidatesFound.begin(), candidatesFound.end(),
                     [&tierOf](const Candidate &a, const Candidate &b)
                     {
                         if (tierOf(a.rank) != tierOf(b.rank))
                         {
                             return tierOf(a.rank) < tierOf(b.rank);
                         }
                         if (a.tokenIndex != b.tokenIndex)
                         {
                             return a.tokenIndex < b.tokenIndex;
                         }
                         if (a.priority != b.priority)
                         {
                             return a.priority > b.priority;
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

        auto translations = search->example->tatoeba_translation_eng(exampleId);
        if (!translations.empty())
        {
            sentence.append("\nEN: ");
            sentence.append(translations.front());
        }

        addExample(sentence);
        ++addedExamples;
    }
}
