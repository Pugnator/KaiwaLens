/*! \file A JLPT word list parser class */
#pragma once
#include "corpus_base.hpp"
#include "base_dict_compiler.hpp"
#include <optional>

class JlptDictCompiler : public BaseDictCompiler
{
  public:
    explicit JlptDictCompiler(const std::string &filename = std::string());

    ~JlptDictCompiler();
    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<JlptDictCompiler> JlptCompilerPtr(const std::string &filename = std::string());

    std::string getSelfName() const override
    {
        return "JLPT";
    };

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    void processJLPTlevel(uint32_t level) const;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};