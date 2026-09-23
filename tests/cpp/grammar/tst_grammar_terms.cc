/**
 * @file tst_grammar_terms.cc
 * @brief Every grammar term the analyzer reports has a phrase (spec 024,
 *        research R17 F11).
 *
 * The grammar window shows the analyzer's tense, polarity, formality, form
 * type and conjugation-table labels through grammar.term.* phrases, so a
 * Russian learner reads Russian grammar terms. A term with no phrase would
 * still show - in English, in the middle of a translated screen - so this
 * runs real analyses and fails on any term English has no phrase for.
 *
 * The part of speech is left out: it can come straight from JMdict, which
 * is dictionary content and stays as the dictionary wrote it (FR-021).
 *
 * Needs the dictionaries; skips, saying so, without them.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include "ui_text.hpp"

#include <set>
#include <string>

namespace
{
// UTF-8 as \x escapes (constitution, Line endings), the word beside each.
const char *const kWords[] = {
    "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B",                                     // 食べる
    "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x81\x9F",                                     // 食べた
    "\xE9\xA3\x9F\xE3\x81\xB9\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93",             // 食べません
    "\xE8\xA1\x8C\xE3\x81\x8F",                                                 // 行く
    "\xE8\xA1\x8C\xE3\x81\x8B\xE3\x81\xAA\xE3\x81\x8B\xE3\x81\xA3\xE3\x81\x9F", // 行かなかった
    "\xE9\xAB\x98\xE3\x81\x84",                                                 // 高い
    "\xE9\xAB\x98\xE3\x81\x8F\xE3\x81\xAA\xE3\x81\x84",                         // 高くない
    "\xE9\x9D\x99\xE3\x81\x8B",                                                 // 静か
    "\xE3\x81\x99\xE3\x82\x8B",                                                 // する
    "\xE6\x9D\xA5\xE3\x82\x8B",                                                 // 来る
    "\xE6\x9B\xB8\xE3\x81\x84\xE3\x81\xA6",                                     // 書いて
    "\xE8\xAA\xAD\xE3\x82\x81\xE3\x82\x8B",                                     // 読める
};
} // namespace

TEST(GrammarTerms, EveryTermTheAnalyzerReportsHasAPhrase)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::UniDic);
    namespace ui = KaiwaUI::Text;
    Grammar::WordAnalyzer analyzer;

    std::set<std::string> terms;
    for (const char *word : kWords)
    {
        const Grammar::WordAnalysisResult r = analyzer.analyze(word);
        if (r.conjugation.has_value())
        {
            terms.insert(r.conjugation->tense);
            terms.insert(r.conjugation->polarity);
            terms.insert(r.conjugation->formality);
            terms.insert(r.conjugation->form_type);
        }
        for (const auto &form : r.conjugation_table)
        {
            terms.insert(form.form_label);
        }
    }
    terms.erase("");
    ASSERT_FALSE(terms.empty()) << "the analyses reported no terms at all";
    for (const std::string &term : terms)
    {
        EXPECT_TRUE(ui::has("grammar.term." + ui::slug(term)))
            << "no phrase grammar.term." << ui::slug(term) << " for the analyzer's term \"" << term << "\"";
    }
}

TEST(GrammarTerms, SlugsAreStable)
{
    namespace ui = KaiwaUI::Text;
    EXPECT_EQ(ui::slug("te-form"), "te_form");
    EXPECT_EQ(ui::slug("Polite Past Negative"), "polite_past_negative");
    EXPECT_EQ(ui::slug("  i-adjective "), "i_adjective");
    EXPECT_EQ(ui::slug("Irregular verb"), "irregular_verb");
}
