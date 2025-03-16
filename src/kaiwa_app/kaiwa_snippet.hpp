#pragma once
#include <string>
#include "kaiwalens.hpp"
#include "logger/log.hpp"
#include <atomic>
#include <thread>
#include <readerwriterqueue.h>

using namespace moodycamel;
class KaiwaSnippetProcessor
{
public:
  static KaiwaSnippetProcessor &get()
  {
    static KaiwaSnippetProcessor instance;
    return instance;
  }

  bool addSnippet(const std::string &snippetText);
  bool addSnippet(const std::wstring &snippetText);
  std::string getProcessedSnippet() const;
  void stop() { shouldStop_ = true; }

private:
  std::string wstring_to_utf8(const std::wstring &str);
  void workerThread();
  KaiwaSnippetProcessor();
  KaiwaSnippetProcessor(const KaiwaSnippetProcessor &) = delete;
  KaiwaSnippetProcessor(KaiwaSnippetProcessor &&) = delete;
  KaiwaSnippetProcessor &operator=(const KaiwaSnippetProcessor &) = delete;
  KaiwaSnippetProcessor &operator=(KaiwaSnippetProcessor &&) = delete;
  ~KaiwaSnippetProcessor();

  std::atomic<bool> shouldStop_;
  std::unique_ptr<ReaderWriterQueue<std::string>> snipQ_;
  std::unique_ptr<ReaderWriterQueue<std::string>> resultsQ_;
  std::thread workerThread_;
};