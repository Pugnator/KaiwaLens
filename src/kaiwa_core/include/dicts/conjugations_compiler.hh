/*! \file The conjugated forms of every JMdict verb and adjective, stored
 *  (spec 015 A003, spec 032 T052, contracts/corpus-changes.md). */
#pragma once
#include "corpus_base.hh"
#include "base_dict_compiler.hh"

#include <memory>
#include <string>

/**
 * @brief Builds ConjugatedForms(entry_id, method, form) from the corpus's own
 * JMdict, through the analyzer's Lua generators (WordAnalyzer::
 * conjugationTable), so a stored row is what the card would generate.
 *
 * Which class an entry conjugates by is ConjugationTables.entryPos's answer;
 * its headword is the one the card shows (the first kanji spelling, else the
 * first reading). A table of the dictionary form alone - a noun that takes
 * する, say - is not stored. Nothing is downloaded: every compile is a full
 * one, after JMdict.
 */
class ConjugationsCompiler : public BaseDictCompiler
{
  public:
    explicit ConjugationsCompiler(const std::string &filename = std::string());
    ~ConjugationsCompiler() override;

    [[nodiscard]] UpdateResult compile(bool force) final;
    [[nodiscard]] bool drop() final;

    static std::unique_ptr<ConjugationsCompiler> Create(const std::string &filename = std::string());

    std::string getSelfName() const override
    {
        return "CONJUGATIONS";
    }

  private:
    [[nodiscard]] bool createTables() final;
    [[nodiscard]] bool parseDictionary(const std::string &filename) final;
    std::shared_ptr<Nihongo::CorpusBase> base_;
};
