#include "kaiwa_snippet.hpp"
#include <set>
#include <codecvt>

SnippetProcessor::SnippetProcessor() : shouldStop_(false)
{
    const int maxSnippets = 3;
    snipQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    resultsQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    workerThread_ = std::thread(&SnippetProcessor::workerThread, this);
    search_.reset(new Search::DictSearch());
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
    std::string snippetText;
    while (!shouldStop_)
    {
        while (snipQ_->try_dequeue(snippetText))
        {
            LOG_DEBUG("Processing user snippet '{}'\n", snippetText);
            //! TODO: Normalize the snippet here
            bool result = resultsQ_->try_enqueue(snippetText);
            if (!result)
            {
                LOG_DEBUG("Failed to enqueue processed snippet");
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    LOG_DEBUG("Snippet processor thread stopped\n");
}

SnippetInfo SnippetProcessor::processInfo()
{
    if (info_.ok)
    {
        return info_;
    }

    info_.clear();
    // Search words by kanji writing AND kana reading as it could be writen in both ways
    auto ids = search_->jmdict->id_by_kanji(processedSnippet_);
    auto read_ids = search_->jmdict->id_by_reading(processedSnippet_);
    ids.insert(ids.end(), read_ids.begin(), read_ids.end());
    // Remove duplicates
    std::set<uint32_t> unique_ids(ids.begin(), ids.end());
    for (const auto &id : unique_ids)
    {
        LOG_DEBUG("Detected word ID: {}\n", id);
        WordInfo wordInfo(id);
        info_.addWordInfo(wordInfo);
    }
    info_.ok = true;
    return info_;
}

bool SnippetProcessor::addSnippet(const std::string &text)
{
    if (!snipQ_->try_enqueue(text))
    {
        return false;
    }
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
    info_.clear();
}

std::string SnippetProcessor::getNextWordSnippet()
{
    auto *item = resultsQ_->peek();
    if (!item)
    {
        return processedSnippet_;
    }
    info_.ok = false;
    std::string normilizdSnippet;
    resultsQ_->try_dequeue(normilizdSnippet);
    LOG_DEBUG("Dequeued snippet: {}\n", normilizdSnippet);
    processedSnippet_ = normilizdSnippet;
    return processedSnippet_;
}

std::string SnippetProcessor::wstring_to_utf8(const std::wstring &str)
{
    std::wstring_convert<std::codecvt_utf8<wchar_t>> myconv;
    return myconv.to_bytes(str);
}

WordInfo::WordInfo(uint32_t id)
{
    id_ = id;
    auto glosses = SnippetProcessor::get().getSearch()->jmdict->gloss_by_id(id);
    addMeaning(glosses);
    auto kanji = SnippetProcessor::get().getSearch()->jmdict->kanji_by_id(id);
    addKanji(kanji);
    auto readings = SnippetProcessor::get().getSearch()->jmdict->reading_by_id(id);
    addReading(readings);
}
   