#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"

namespace SQLite
{
  class Statement;
}

class JmdictCompilerV2 : public BaseDictCompiler
{
public:
  static std::unique_ptr<JmdictCompilerV2> Create(const std::string &filename = std::string());
  ~JmdictCompilerV2();

  [[nodiscard]] UpdateResult compile(bool force) override;
  [[nodiscard]] bool drop() override;
  [[nodiscard]] const std::string getSelfName() const override;

private:
  explicit JmdictCompilerV2(const std::string &filename);

  [[nodiscard]] bool createTables() override;
  [[nodiscard]] bool parseDictionary(const std::string &filename) override;

  bool prepareStatements();
  void clearStatements();

  struct EntryData;
  void flushEntry(const EntryData &entry);
  [[nodiscard]] bool validatePopulatedTables() const;

  void logProgress(uint32_t entriesProcessed, uint32_t totalEstimate) const;

  std::shared_ptr<Nihongo::CorpusBase> base_;

  std::unique_ptr<SQLite::Statement> insertKanjiStmt_;
  std::unique_ptr<SQLite::Statement> insertReadStmt_;
  std::unique_ptr<SQLite::Statement> insertSenseStmt_;
  std::unique_ptr<SQLite::Statement> insertGlossStmt_;
  std::unique_ptr<SQLite::Statement> insertPosStmt_;
  std::unique_ptr<SQLite::Statement> insertMiscStmt_;
};
