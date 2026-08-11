#pragma once

#include <string>
#include <algorithm>
#include <cctype>
#include <utility>
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include <atomic>
#include <thread>
#include <mutex>
#include <functional>
#include <readerwriterqueue.h>

using namespace moodycamel;

inline std::string trimTrailingWhitespaceCopy(const std::string &value)
{
    std::string result = value;
    while (!result.empty())
    {
        unsigned char ch = static_cast<unsigned char>(result.back());
        if (!std::isspace(ch))
        {
            break;
        }
        result.pop_back();
    }
    return result;
}

class WordInfo
{
  public:
    /// @param surface The form as it appeared in the scanned text, when the
    ///        lookup came from a token. Kept so the card can put the reading
    ///        over the conjugated word the user is actually looking at
    ///        (#289 §3); empty when the entry was reached some other way.
    explicit WordInfo(uint32_t id, bool includeExamples = true, std::string surface = {});
    void addReading(const std::string &reading)
    {
        auto cleaned = trimTrailingWhitespaceCopy(reading);
        if (!cleaned.empty())
        {
            readings_.push_back(std::move(cleaned));
        }
    }
    void addReading(const std::vector<std::string> &readings)
    {
        readings_.reserve(readings_.size() + readings.size());
        for (const auto &value : readings)
        {
            addReading(value);
        }
    }
    void addMeaning(const std::string &meaning)
    {
        auto cleaned = trimTrailingWhitespaceCopy(meaning);
        if (!cleaned.empty())
        {
            meanings_.push_back(std::move(cleaned));
        }
    }
    void addMeaning(const std::vector<std::string> &meanings)
    {
        meanings_.reserve(meanings_.size() + meanings.size());
        for (const auto &value : meanings)
        {
            addMeaning(value);
        }
    }
    void addExample(const std::string &example)
    {
        auto cleaned = trimTrailingWhitespaceCopy(example);
        if (!cleaned.empty())
        {
            examples_.push_back(std::move(cleaned));
        }
    }
    void addExample(const std::vector<std::string> &examples)
    {
        examples_.reserve(examples_.size() + examples.size());
        for (const auto &value : examples)
        {
            addExample(value);
        }
    }
    void addKanji(const std::string &kanji)
    {
        auto cleaned = trimTrailingWhitespaceCopy(kanji);
        if (cleaned.empty())
        {
            return;
        }

        if (std::find(kanji_.begin(), kanji_.end(), cleaned) == kanji_.end())
        {
            kanji_.push_back(std::move(cleaned));
        }
    }
    void addKanji(const std::vector<std::string> &kanji)
    {
        for (const auto &literal : kanji)
        {
            addKanji(literal);
        }
    }
    void clear()
    {
        id_ = 0;
        readings_.clear();
        meanings_.clear();
        examples_.clear();
        kanji_.clear();
        surface_.clear();
    }

    uint32_t getId() const
    {
        return id_;
    }
    const std::vector<std::string> &getReadings() const
    {
        return readings_;
    }
    const std::vector<std::string> &getMeanings() const
    {
        return meanings_;
    }
    const std::vector<std::string> &getExamples() const
    {
        return examples_;
    }
    const std::vector<std::string> &getKanji() const
    {
        return kanji_;
    }
    /// The token text this entry was matched from — conjugated, as scanned.
    /// Empty when the entry was not reached through a token.
    const std::string &getSurface() const
    {
        return surface_;
    }

  private:
    uint32_t id_;
    std::vector<std::string> readings_;
    std::vector<std::string> meanings_;
    std::vector<std::string> examples_;
    std::vector<std::string> kanji_;
    std::string surface_;
};

class SnippetInfo
{
  public:
    bool ok = false;
    void clear()
    {
        ok = false;
        words_.clear();
    }

    void addWordInfo(const WordInfo &wordInfo)
    {
        words_.push_back(wordInfo);
    }
    void clearWordInfo()
    {
        words_.clear();
    }
    const std::vector<WordInfo> &getWords() const
    {
        return words_;
    }

  private:
    std::vector<WordInfo> words_;
};

class SnippetProcessor
{
  public:
    /// Hover-lookup pipeline: owns a worker thread and a private DictSearch.
    ///
    /// Threading: the accessors below are individually safe (snapshot() takes
    /// a shared_ptr copy; the queue is lock-free). getSearch() is NOT — see
    /// searchMutex() and #328, where two callers query the returned pointer
    /// without holding it.
    ///
    /// Lifetime: function-local static. The worker thread is started in the
    /// constructor and joined in the destructor, so stop() must be called
    /// before exit or shutdown blocks on an in-flight lookup.
    static SnippetProcessor &get();

    bool addSnippet(const std::string &snippetText);
    bool addSnippet(const std::wstring &snippetText);
    std::string getNextWordSnippet();
    /// Cheap snapshot of the current result — a shared_ptr copy, never null.
    /// The word-info window renders every frame; returning SnippetInfo by value
    /// deep-copied every word/reading/meaning/example per frame (#284).
    std::shared_ptr<const SnippetInfo> snapshot() const;
    Search::DictSearch *getSearch()
    {
        return search_.get();
    }
    /// Serializes access to getSearch(): the snippet worker and the OCR worker
    /// (tokenizeForDisplay) both query it, and DictSearch's statement caches are
    /// not thread-safe. Hold this while using the search object.
    std::mutex &searchMutex()
    {
        return searchMutex_;
    }
    void clearSnippet();
    void stop()
    {
        shouldStop_ = true;
    }
    void setFetchExamples(bool enable)
    {
        fetchExamples_.store(enable, std::memory_order_release);
    }
    bool shouldFetchExamples() const
    {
        return fetchExamples_.load(std::memory_order_acquire);
    }
    bool isLoading() const
    {
        return isLoading_.load(std::memory_order_acquire);
    }

  private:
    SnippetInfo buildInfoForSnippet(const std::string &snippetText);
    std::string wstring_to_utf8(const std::wstring &str);
    void workerThread();
    SnippetProcessor();
    SnippetProcessor(const SnippetProcessor &) = delete;
    SnippetProcessor(SnippetProcessor &&) = delete;
    SnippetProcessor &operator=(const SnippetProcessor &) = delete;
    SnippetProcessor &operator=(SnippetProcessor &&) = delete;
    ~SnippetProcessor();

    /**
     * @brief Build the card contents for @p snippetText.
     *
     * @param includeExamples Fetch example sentences per entry. The card is
     *        published once without them and again with them, so it opens
     *        immediately and fills in.
     * @param abandon Polled between entries; when it returns true the build
     *        stops early and the partial result must not be published. The
     *        worker is single-threaded, so a hover that is no longer wanted
     *        is a hover that is delaying the one that is.
     */
    SnippetInfo buildInfoCore(const std::string &snippetText, bool includeExamples,
                              const std::function<bool()> &abandon = {});

    std::atomic<bool> shouldStop_;
    // Blocking queue: the worker wakes on enqueue instead of polling — the old
    // 100 ms sleep added up to 100 ms to every hover lookup (#284).
    std::unique_ptr<BlockingReaderWriterQueue<std::string>> snipQ_;
    std::unique_ptr<ReaderWriterQueue<std::string>> resultsQ_;
    std::thread workerThread_;

    std::unique_ptr<Search::DictSearch> search_;
    std::mutex searchMutex_;

    std::string processedSnippet_;
    std::shared_ptr<const SnippetInfo> info_ = std::make_shared<const SnippetInfo>();
    mutable std::mutex infoMutex_;
    std::atomic<bool> isLoading_;
    std::atomic<bool> fetchExamples_;
};