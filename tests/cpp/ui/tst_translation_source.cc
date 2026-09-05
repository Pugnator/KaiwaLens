/**
 * @file tst_translation_source.cc
 * @brief The translation line's invariant (spec 022, US4, SC-005).
 *
 * One rule matters more than the rest: text is never shown without a named
 * source. Everything else here is a way that rule could be broken.
 */
#include "translation_source.hpp"

#include <gtest/gtest.h>

using KaiwaUI::buildTranslationLine;
using KaiwaUI::noTranslationMessage;
using KaiwaUI::TranslationSourceKind;

namespace
{
constexpr std::time_t kNow = 1'757'000'000;
} // namespace

TEST(TranslationSource, TextIsNeverShownWithoutANamedSource)
{
    // The invariant, asserted directly rather than inferred from the cases
    // below - every path must satisfy it, including ones added later.
    const std::string inputs[] = {"", "It was raining.", "翻訳"};
    for (const auto &corpus : inputs)
    {
        for (const auto &name : inputs)
        {
            for (const auto &text : inputs)
            {
                const auto line = buildTranslationLine(corpus, name, text, "", kNow);
                if (!line.text.empty())
                {
                    EXPECT_FALSE(line.sourceName.empty())
                        << "text shown with no source: corpus='" << corpus << "' name='" << name << "'";
                }
            }
        }
    }
}

TEST(TranslationSource, CorpusTextIsNamedAsTheCorpus)
{
    const auto line = buildTranslationLine("It was raining.", "", "", "", kNow);
    EXPECT_EQ(line.source, TranslationSourceKind::Corpus);
    EXPECT_EQ(line.text, "It was raining.");
    EXPECT_FALSE(line.sourceName.empty());
    EXPECT_EQ(line.at, kNow);
    EXPECT_TRUE(line.failure.empty());
}

TEST(TranslationSource, AnUnconfiguredTranslatorIsNeverUsed)
{
    // FR-009: a translator the learner did not configure is never contacted,
    // so nothing it "returned" may reach the screen - whatever a caller
    // passes. Without this the first bug to add a default endpoint would
    // silently start sending subtitles to a third party.
    const auto line = buildTranslationLine("", "", "some text from somewhere", "", kNow);
    EXPECT_EQ(line.source, TranslationSourceKind::None);
    EXPECT_TRUE(line.text.empty());
    EXPECT_TRUE(line.sourceName.empty());
}

TEST(TranslationSource, AConfiguredTranslatorIsLabelledWithItsName)
{
    const auto line = buildTranslationLine("", "DeepL", "It was raining.", "", kNow);
    EXPECT_EQ(line.source, TranslationSourceKind::External);
    EXPECT_EQ(line.sourceName, "DeepL");
    EXPECT_EQ(line.text, "It was raining.");
}

TEST(TranslationSource, AFailedTranslatorSaysSoAndDoesNotFallBack)
{
    // The dangerous failure mode: showing the corpus's text under the
    // translator's name, or showing nothing and letting the learner think
    // the line simply has no meaning.
    const auto line = buildTranslationLine("", "DeepL", "", "timeout", kNow);
    EXPECT_EQ(line.source, TranslationSourceKind::None);
    EXPECT_TRUE(line.text.empty());
    EXPECT_NE(line.failure.find("DeepL"), std::string::npos) << line.failure;
}

TEST(TranslationSource, TheCorpusWinsWhenBothCouldAnswer)
{
    // Offline, exact and free beats a network round trip.
    const auto line = buildTranslationLine("From the corpus.", "DeepL", "From DeepL.", "", kNow);
    EXPECT_EQ(line.source, TranslationSourceKind::Corpus);
    EXPECT_EQ(line.text, "From the corpus.");
}

TEST(TranslationSource, TheEmptyStateNamesTheFactAndTheFix)
{
    // Constitution IV: a message that only states a problem is unfinished.
    const std::string msg = noTranslationMessage();
    EXPECT_NE(msg.find("No translation"), std::string::npos);
    EXPECT_NE(msg.find("Settings"), std::string::npos) << "the reader must be told what they can do: " << msg;
}
