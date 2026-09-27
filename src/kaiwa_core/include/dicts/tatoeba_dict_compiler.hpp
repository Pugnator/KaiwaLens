/*! \file A Tatoeba Examples parser class */

#pragma once

#include <string>
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"

class TatoebaDictCompiler : public BaseDictCompiler
{
  public:
    explicit TatoebaDictCompiler(const std::string &filename = std::string());

    ~TatoebaDictCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<TatoebaDictCompiler> TatoebaCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override;

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string & /*filename*/) override
    {
        return true;
    }
    [[nodiscard]] bool parseSentences(const std::string &filename, TableName tableName) const;
    [[nodiscard]] bool parseJPNRUSLinks(const std::string &filename) const;
    [[nodiscard]] bool parseJPNENGLinks(const std::string &filename) const;
    [[nodiscard]] bool parseTranscriptions(const std::string &filename) const;
    [[nodiscard]] bool parseIndices(const std::string &filename) const;
    [[nodiscard]] bool postProcess() const;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
