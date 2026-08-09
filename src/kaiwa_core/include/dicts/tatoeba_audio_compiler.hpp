/*! \file A Tatoeba Audio parser class */

#pragma once

#include <string>
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"

class TatoebaAudioCompiler : public BaseDictCompiler
{
  public:
    explicit TatoebaAudioCompiler(const std::string &filename = std::string());

    ~TatoebaAudioCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<TatoebaAudioCompiler> TatoebaAudioCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override;

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
