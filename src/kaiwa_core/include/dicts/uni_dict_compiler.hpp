/*! \file A WordNet Examples parser class */

#pragma once

#include <string>
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"

class UniDictCompiler : public BaseDictCompiler
{
  public:
    explicit UniDictCompiler(const std::string &filename = std::string());

    ~UniDictCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<UniDictCompiler> UniDictCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override;

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
