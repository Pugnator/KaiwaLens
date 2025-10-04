#pragma once

#include <string>
#include <algorithm>
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include <atomic>
#include <thread>
#include <mutex>
#include <readerwriterqueue.h>

using namespace moodycamel;

class WordInfo
{
public:
  explicit WordInfo(uint32_t id, bool includeExamples = true);
  void addReading(const std::string &reading) { readings_.push_back(reading); }
  void addReading(const std::vector<std::string> &readings)
  {
    readings_.insert(readings_.end(), readings.begin(), readings.end());
  }
  void addMeaning(const std::string &meaning) { meanings_.push_back(meaning); }
  void addMeaning(const std::vector<std::string> &meanings)
  {
    meanings_.insert(meanings_.end(), meanings.begin(), meanings.end());
  }
  void addExample(const std::string &example) { examples_.push_back(example); }
  void addExample(const std::vector<std::string> &examples)
  {
    examples_.insert(examples_.end(), examples.begin(), examples.end());
  }
  void addKanji(const std::string &kanji)
  {
    if (kanji.empty())
    {
      return;
    }

    if (std::find(kanji_.begin(), kanji_.end(), kanji) == kanji_.end())
    {
      kanji_.push_back(kanji);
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
  }

  uint32_t getId() const { return id_; }
  const std::vector<std::string> &getReadings() const { return readings_; }
  const std::vector<std::string> &getMeanings() const { return meanings_; }
  const std::vector<std::string> &getExamples() const { return examples_; }
  const std::vector<std::string> &getKanji() const { return kanji_; }

private:
  uint32_t id_;
  std::vector<std::string> readings_;
  std::vector<std::string> meanings_;
  std::vector<std::string> examples_;
  std::vector<std::string> kanji_;
};

class SnippetInfo
{
public:
  bool ok;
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
  static SnippetProcessor &get();

  bool addSnippet(const std::string &snippetText);
  bool addSnippet(const std::wstring &snippetText);
  std::string getNextWordSnippet();
  SnippetInfo processInfo();
  Search::DictSearch *getSearch() { return search_.get(); }
  void clearSnippet();
  void stop() { shouldStop_ = true; }
  void setFetchExamples(bool enable) { fetchExamples_.store(enable, std::memory_order_release); }
  bool shouldFetchExamples() const { return fetchExamples_.load(std::memory_order_acquire); }
  bool isLoading() const { return isLoading_.load(std::memory_order_acquire); }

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

  std::atomic<bool> shouldStop_;
  std::unique_ptr<ReaderWriterQueue<std::string>> snipQ_;
  std::unique_ptr<ReaderWriterQueue<std::string>> resultsQ_;
  std::thread workerThread_;

  std::unique_ptr<Search::DictSearch> search_;

  std::string processedSnippet_;
  SnippetInfo info_;
  mutable std::mutex infoMutex_;
  std::atomic<bool> isLoading_;
  std::atomic<bool> fetchExamples_;
};