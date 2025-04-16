#include "kaiwa_snippet.hpp"
#include <codecvt>

KaiwaSnippetProcessor::KaiwaSnippetProcessor() : shouldStop_(false)
{
    const int maxSnippets = 3;
    snipQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    resultsQ_.reset(new ReaderWriterQueue<std::string>(maxSnippets));
    workerThread_ = std::thread(&KaiwaSnippetProcessor::workerThread, this);
}

KaiwaSnippetProcessor::~KaiwaSnippetProcessor()
{
    if (workerThread_.joinable())
    {
        workerThread_.join();
    }
}

KaiwaSnippetProcessor &KaiwaSnippetProcessor::get()
{
    static KaiwaSnippetProcessor instance;
    return instance;
}

void KaiwaSnippetProcessor::workerThread()
{
    LOG_DEBUG("Snippet processor thread started\n");
    std::string snippetText;
    while (!shouldStop_)
    {
        while (snipQ_->try_dequeue(snippetText))
        {
            LOG_DEBUG("Processing snippet '{}'\n", snippetText);
            auto search = std::make_unique<Search::DictSearch>();
            auto results = search->jmdict->id_by_kanji(snippetText);
            for (auto &result : results)
            {
                printf("ID: %d\n", result);
            }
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

bool KaiwaSnippetProcessor::addSnippet(const std::string &text)
{
    if (!snipQ_->try_enqueue(text))
    {
        return false;
    }
    return true;
}

bool KaiwaSnippetProcessor::addSnippet(const std::wstring &text)
{
    return addSnippet(wstring_to_utf8(text));
}

std::string KaiwaSnippetProcessor::getNextSnippet()
{
    std::string *item = resultsQ_->peek();
    if (item)
    {
        resultsQ_->try_dequeue(processedSnippet_);
    }
    return processedSnippet_;
}

std::string KaiwaSnippetProcessor::wstring_to_utf8(const std::wstring &str)
{
    std::wstring_convert<std::codecvt_utf8<wchar_t>> myconv;
    return myconv.to_bytes(str);
}