/*! \file A Tatoeba Examples parser class */

#pragma once

#include <string>
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"

class TatoebaCompiler : public BaseDictCompiler
{
private:
  explicit TatoebaCompiler(const std::string &filename = std::string());

public:
  ~TatoebaCompiler();
  [[nodiscard]] UpdateResult compile(bool force) final;
  [[nodiscard]] bool drop() final;

  static std::unique_ptr<TatoebaCompiler> TatoebaCompilerPtr(const std::string &filename = std::string());

  const std::string getSelfName() const;

private:
  [[nodiscard]] bool createTables() final;
  bool parseDictionary(const std::string &filename) { return true; };
  bool parseSentences(const std::string &filename, TableName tableName);
  bool parseJPNRUSLinks(const std::string &filename);
  bool parseJPNENGLinks(const std::string &filename);
  bool parseTranscriptions(const std::string &filename);
  bool parseIndices(const std::string &filename);
  bool postProcess();
  std::shared_ptr<Nihongo::CorpusBase> base_;
};
