#include "kaiwa_snippet.hpp"
#include "nihongo/unicode_convert.hpp"
#include "logger/log.hpp"
#include <set>
#include <cstddef>
#include <mutex>
#include <utility>

SnippetProcessor::SnippetProcessor() : shouldStop_(false), isLoading_(false), fetchExamples_(true)
{
    const int maxSnippets = 3;
    snipQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    resultsQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    workerThread_ = std::thread(&SnippetProcessor::workerThread, this);
    info_.clear();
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

    std::string snippetText;
    while (!shouldStop_)
    {
        while (snipQ_->try_dequeue(snippetText))
        {
            LOG_DEBUG("Processing user snippet '{}'\n", snippetText);
            //! TODO: Normalize the snippet here
            SnippetInfo computedInfo = buildInfoForSnippet(snippetText);
            bool enqueued = false;
            while (!shouldStop_ && !enqueued)
            {
                std::string dropped;
                while (resultsQ_->try_dequeue(dropped))
                {
                }
                enqueued = resultsQ_->try_enqueue(snippetText);
                if (!enqueued)
                {
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                }
            }
            if (enqueued)
            {
                {
                    std::lock_guard<std::mutex> lock(infoMutex_);
                    info_ = std::move(computedInfo);
                }
                isLoading_.store(false, std::memory_order_release);
            }
            else
            {
                LOG_DEBUG("Snippet processing stopped before enqueueing result\n");
                isLoading_.store(false, std::memory_order_release);
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    LOG_DEBUG("Snippet processor thread stopped\n");
}

SnippetInfo SnippetProcessor::processInfo()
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
        info_.clear();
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
        info_.clear();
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
    SnippetInfo newInfo;
    newInfo.clear();

    if (!search_)
    {
        LOG_DEBUG("DictSearch not available when processing snippet '{}'\n", snippetText);
        return newInfo;
    }

    if (!search_->jmdict)
    {
        LOG_DEBUG("JMDICT search not available when processing snippet '{}'\n", snippetText);
        return newInfo;
    }

    // Search words by kanji writing AND kana reading as it could be writen in both ways
    Grammar::Stemmer stemmer;
    stemmer.setWord(snippetText);
    std::string stemmed = stemmer.getStemmed();

    LOG_DEBUG("Original snippet: '{}', stemmed to '{}'\n", snippetText, stemmed);

    auto ids = search_->jmdict->id_by_kanji(snippetText);
    auto read_ids = search_->jmdict->id_by_reading(snippetText);
    ids.insert(ids.end(), read_ids.begin(), read_ids.end());

    std::set<uint32_t> unique_ids(ids.begin(), ids.end());
    for (const auto &id : unique_ids)
    {
        LOG_DEBUG("Detected word ID: {}\n", id);
        bool includeExamples = fetchExamples_.load(std::memory_order_acquire);
        WordInfo wordInfo(id, includeExamples);
        newInfo.addWordInfo(wordInfo);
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

WordInfo::WordInfo(uint32_t id, bool includeExamples)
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
