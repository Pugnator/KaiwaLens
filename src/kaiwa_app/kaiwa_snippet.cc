#include "kaiwa_snippet.hpp"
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

SnippetProcessor::SnippetProcessor() : shouldStop_(false), isLoading_(false), fetchExamples_(true)
{
    const int maxSnippets = 3;
    snipQ_.reset(new BlockingReaderWriterQueue<std::string>(maxSnippets));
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

SnippetProcessor &SnippetProcessor::get()
{
    static SnippetProcessor instance;
    return instance;
}

void SnippetProcessor::workerThread()
{
    LOG_DEBUG("Snippet processor thread started\n");

    // Initialise DictSearch on the worker thread so it doesn't block the
    // GUI during startup (opening the SQLite DB + ensureIndexes + ANALYZE
    // can take several seconds).
    search_.reset(new Search::DictSearch());
    LOG_DEBUG("DictSearch initialised on worker thread\n");

    // Pre-warm the tokenizer surface index (#268) so its one-time build
    // (~0.5 s bulk load) happens here instead of on the first capture.
    if (search_->jmdict)
    {
        std::lock_guard<std::mutex> lock(searchMutex_);
        Tokenizer::JMDictTokenizerDict warmup(search_->jmdict.get());
        warmup.contains(U"の");
    }

    std::string snippetText;
    while (!shouldStop_)
    {
        // Blocking dequeue: wakes immediately on enqueue; the timeout only
        // exists so shouldStop_ is observed promptly.
        if (!snipQ_->wait_dequeue_timed(snippetText, std::chrono::milliseconds(200)))
        {
            continue;
        }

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

        // ── Slow pass: examples — skipped when a newer hover already queued
        // another word (the user has moved on). ──
        if (shouldFetchExamples() && !shouldStop_ && snipQ_->peek() == nullptr)
        {
            std::lock_guard<std::mutex> lock(searchMutex_);
            SnippetInfo withExamples = buildInfoCore(snippetText, true);
            if (snipQ_->peek() == nullptr)
            {
                publish(std::move(withExamples));
            }
        }
    }
    LOG_DEBUG("Snippet processor thread stopped\n");
}

std::shared_ptr<const SnippetInfo> SnippetProcessor::snapshot() const
{
    std::lock_guard<std::mutex> lock(infoMutex_);
    return info_;
}

bool SnippetProcessor::addSnippet(const std::string &text)
{
    if (!snipQ_->try_enqueue(text))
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

bool SnippetProcessor::addSnippet(const std::wstring &text)
{
    return addSnippet(wstring_to_utf8(text));
}

void SnippetProcessor::clearSnippet()
{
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

SnippetInfo SnippetProcessor::buildInfoCore(const std::string &snippetText, bool includeExamples)
{
    SnippetInfo newInfo;
    newInfo.clear();

    if (!search_ || !search_->jmdict)
    {
        LOG_DEBUG("DictSearch/JMDICT not available for snippet '{}'\n", snippetText);
        return newInfo;
    }

    // ── Step 1: tokenize the snippet so each word is looked up independently ──
    Tokenizer::JMDictTokenizerDict tokDict(search_->jmdict.get());
    Tokenizer::Options opts;
    opts.morph_recheck = search_->unidict && !DictManagement::isUniDicEmpty();
    Grammar::UniDicLemmatizerSource morphSrc(search_->unidict.get());
    // Engine chosen by the factory (#317). MeCab tokens carry the same
    // known/dict_id shape, so the stemmer-fallback flow below is unchanged.
    const auto tk = Tokenizer::makeTokenizer(tokDict, opts, opts.morph_recheck ? &morphSrc : nullptr);

    const std::vector<Tokenizer::Token> tokens = tk->tokenize(snippetText);
    LOG_DEBUG("Snippet '{}' tokenised into {} token(s)\n", snippetText, tokens.size());

    // id -> the token surface that reached it. A set of bare ids used to be
    // enough, but the card now draws the reading over the *conjugated* word
    // (#289 §3), and that needs to know which token produced the entry.
    // First writer wins: when two tokens in one snippet resolve to the same
    // entry, the earlier one is the one the reader is looking at.
    std::map<uint32_t, std::string> unique_ids;
    const auto remember = [&unique_ids](uint32_t id, const std::string &surface) { unique_ids.emplace(id, surface); };

    for (const Tokenizer::Token &tok : tokens)
    {
        // ── Direct JMDict hit (tokenizer already resolved the id) ──
        if (tok.known && tok.dict_id.has_value())
        {
            LOG_DEBUG("  Token '{}' → JMDict id={}\n", tok.text, *tok.dict_id);
            remember(*tok.dict_id, tok.text);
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
            auto kanji_ids = search_->jmdict->id_by_kanji(term);
            auto reading_ids = search_->jmdict->id_by_reading(term);
            if (!kanji_ids.empty() || !reading_ids.empty())
            {
                LOG_DEBUG("  Token '{}' candidate '{}' → {} kanji, {} reading matches\n", tok.text, term,
                          kanji_ids.size(), reading_ids.size());
            }
            for (uint32_t id : kanji_ids)
            {
                remember(id, tok.text);
            }
            for (uint32_t id : reading_ids)
            {
                remember(id, tok.text);
            }
        }
    }

    for (const auto &[id, surface] : unique_ids)
    {
        LOG_DEBUG("  Adding WordInfo id={} surface='{}'\n", id, surface);
        newInfo.addWordInfo(WordInfo(id, includeExamples, surface));
    }
    newInfo.ok = true;
    return newInfo;
}

std::string SnippetProcessor::wstring_to_utf8(const std::wstring &str)
{
    if (str.empty())
    {
        return std::string();
    }

    return UnicodeConvert::toUTF8(str);
}

WordInfo::WordInfo(uint32_t id, bool includeExamples, std::string surface) : surface_(std::move(surface))
{
    id_ = id;
    auto *search = SnippetProcessor::get().getSearch();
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
