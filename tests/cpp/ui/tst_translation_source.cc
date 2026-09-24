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
    // The fact is on the strip; the fix is one hover away (FR-008), so the
    // strip does not repeat it under every line of a film.
    const auto none = buildTranslationLine("", "", "", "", kNow);
    const std::string row = KaiwaUI::translationRowText(none);
    EXPECT_EQ(row, noTranslationMessage());
    EXPECT_NE(row.find("No translation"), std::string::npos);
    const std::string note = KaiwaUI::translationNote(none);
    EXPECT_NE(note.find("Settings"), std::string::npos) << "the reader must be told what they can do: " << note;
}

TEST(TranslationSource, ARowSaysWhereItsTextCameFrom)
{
    const auto corpus = buildTranslationLine("It was raining.", "", "", "", kNow);
    const std::string row = KaiwaUI::translationRowText(corpus);
    EXPECT_NE(row.find("It was raining."), std::string::npos);
    EXPECT_NE(row.find(corpus.sourceName), std::string::npos);
    EXPECT_FALSE(KaiwaUI::translationNote(corpus).empty()) << "pointing at it says when";

    const auto external = buildTranslationLine("", "LibreTranslate", "It rains.", "", kNow);
    EXPECT_NE(KaiwaUI::translationRowText(external).find("LibreTranslate"), std::string::npos);
    EXPECT_NE(KaiwaUI::translationNote(external).find("LibreTranslate"), std::string::npos);
}

TEST(TranslationSource, AFailureIsWhatTheRowSays)
{
    const auto failed = buildTranslationLine("", "LibreTranslate", "", "", kNow);
    EXPECT_EQ(KaiwaUI::translationRowText(failed), failed.failure);
    EXPECT_NE(failed.failure.find("LibreTranslate"), std::string::npos);
    EXPECT_NE(KaiwaUI::translationNote(failed).find("Settings"), std::string::npos) << "and where to fix it";
}

TEST(TranslationSource, APendingLineClaimsNothing)
{
    KaiwaUI::TranslationLine pending;
    pending.pending = true;
    const std::string row = KaiwaUI::translationRowText(pending);
    EXPECT_NE(row, noTranslationMessage()) << "not looked up yet is not the same as none";
    EXPECT_FALSE(row.empty());
    EXPECT_TRUE(KaiwaUI::translationNote(pending).empty());
    EXPECT_EQ(KaiwaUI::describeTranslation(pending), "pending");
}
