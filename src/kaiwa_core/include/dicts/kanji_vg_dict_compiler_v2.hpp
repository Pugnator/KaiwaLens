#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <unordered_map>

#include "base_dict_compiler.hpp"
#include "corpus_base.hpp"
#include <util/string_hash.hpp>

namespace SQLite
{
class Statement;
}

class KanjiVgDictCompilerV2 : public BaseDictCompiler
{
  public:
    static std::unique_ptr<KanjiVgDictCompilerV2> Create(const std::string &filename = std::string());
    ~KanjiVgDictCompilerV2();

    [[nodiscard]] UpdateResult compile(bool force) override;
    [[nodiscard]] bool drop() override;
    [[nodiscard]] std::string getSelfName() const override;

    explicit KanjiVgDictCompilerV2(const std::string &filename);

  private:
    [[nodiscard]] bool createTables() override;
    [[nodiscard]] bool parseDictionary(const std::string &filename) override;

    bool prepareStatements();
    void clearStatements();

    void updateGraphics(const std::string &kanjiId);
    [[nodiscard]] std::string file2base64(const std::string &filename) const;

    SQLite::Statement &prepareGroupUpdateStatement(const std::string &columnName);

    void logProgress(uint32_t processed, uint32_t totalEstimate) const;

    std::shared_ptr<Nihongo::CorpusBase> base_;

    std::unique_ptr<SQLite::Statement> insertKanjiStmt_;
    std::unique_ptr<SQLite::Statement> insertGroupStmt_;
    std::unique_ptr<SQLite::Statement> insertStrokeStmt_;
    std::unordered_map<std::string, std::unique_ptr<SQLite::Statement>, StringHash, std::equal_to<>>
        groupUpdateStatements_;

    mutable uint32_t lastProgress_ = 0;

    std::string filenameVG_;
    std::string currentID_;
};
