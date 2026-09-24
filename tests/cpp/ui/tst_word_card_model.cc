/**
 * @file tst_word_card_model.cc
 * @brief Header model for the redesigned word card (issue #338).
 *
 * The mockup's example is the test: 食べません scanned, 食べる/たべる in the
 * dictionary, "negative" bracketed under the tail.
 */

#include <gtest/gtest.h>

#include "word_card_model.hpp"

namespace
{
using Grammar::ConstructionMatch;
using KaiwaUI::buildWordCardModel;
using KaiwaUI::cardCodepointCount;
using KaiwaUI::cardUtf8Prefix;

TEST(WordCardModel, TheMockupCase)
{
    // 食べません: stem 食べ (2 codepoints shared with 食べる), construction
    // ません over codepoints [2,6), reading mapped onto the inflected form.
    const ConstructionMatch negative{"ません", "polite-negative", "～ません (polite negative)", "does not", 2, 6};
    const auto model = buildWordCardModel("食べません", "食べる", "たべる", "to eat", {negative});

    EXPECT_EQ(model.surface, "食べません");
    EXPECT_EQ(model.inflectedReading, "たべません");
    EXPECT_EQ(model.dictionaryForm, "食べる");
    EXPECT_EQ(model.gloss, "to eat");

    EXPECT_EQ(model.stem.from, 0u);
    EXPECT_EQ(model.stem.to, 2u); // 食べ

    ASSERT_EQ(model.constructions.size(), 1u);
    EXPECT_EQ(model.constructions[0].from, 2u);
    EXPECT_EQ(model.constructions[0].to, 5u); // clipped to the surface (5 cp)
    EXPECT_EQ(model.constructions[0].label, "polite negative");
}

TEST(WordCardModel, UninflectedWordGetsNoStemBracket)
{
    // Bracketing all of 食べる when 食べる was scanned annotates nothing.
    const auto model = buildWordCardModel("食べる", "食べる", "たべる", "to eat", {});
    EXPECT_EQ(model.stem.from, model.stem.to);
    EXPECT_EQ(model.inflectedReading, "たべる");
}

TEST(WordCardModel, GodanTailMapsTheReading)
{
    // 書いて against 書く/かく: stem 書, reading かいて.
    const auto model = buildWordCardModel("書いて", "書く", "かく", "to write", {});
    EXPECT_EQ(model.inflectedReading, "かいて");
    EXPECT_EQ(model.stem.from, 0u);
    EXPECT_EQ(model.stem.to, 1u);
}

TEST(WordCardModel, UnalignableReadingFallsBackToTheDictionaryForm)
{
    // Unrelated surface: mapping たべる onto 飲みます would be fabrication.
    // The card shows the dictionary reading rather than a wrong inflected one.
    const auto model = buildWordCardModel("飲みます", "食べる", "たべる", "to eat", {});
    EXPECT_EQ(model.inflectedReading, "たべる");
}

TEST(WordCardModel, LabelExtractsTheParenthetical)
{
    const ConstructionMatch m{"なければならない", "obligation", "～なければならない (obligation)", "must", 0, 8};
    const auto model = buildWordCardModel("なければならない", "", "", "", {m});
    ASSERT_EQ(model.constructions.size(), 1u);
    EXPECT_EQ(model.constructions[0].label, "obligation");
}

TEST(WordCardModel, OutOfRangeSpansAreClippedOrDropped)
{
    const ConstructionMatch beyond{"x", "id", "name", "", 10, 20}; // wholly past the end
    const ConstructionMatch straddle{"x", "id2", "n2", "", 1, 99}; // reaches past the end
    const auto model = buildWordCardModel("食べる", "食べる", "たべる", "", {beyond, straddle});
    ASSERT_EQ(model.constructions.size(), 1u);
    EXPECT_EQ(model.constructions[0].from, 1u);
    EXPECT_EQ(model.constructions[0].to, 3u);
}

TEST(WordCardModel, KanaOnlyWordWorks)
{
    // No kanji anywhere: reading equals the surface mapping through itself.
    const auto model = buildWordCardModel("たべません", "たべる", "たべる", "to eat", {});
    EXPECT_EQ(model.stem.to, 2u); // たべ shared
    EXPECT_EQ(model.inflectedReading, "たべません");
}

TEST(WordCardModel, InflectionLabelBracketsTheTail)
{
    // No construction matched, but the analyzer said "polite negative":
    // the tail ません gets the bracket, exactly the mockup.
    const auto model = buildWordCardModel("食べません", "食べる", "たべる", "to eat", {}, "polite negative");
    ASSERT_EQ(model.constructions.size(), 1u);
    EXPECT_EQ(model.constructions[0].from, 2u);
    EXPECT_EQ(model.constructions[0].to, 5u);
    EXPECT_EQ(model.constructions[0].label, "polite negative");
}

TEST(WordCardModel, ConstructionOverTheTailWinsOverTheInflectionLabel)
{
    // てしまった is in the catalogue; naming the same span twice says
    // nothing twice, so the richer construction keeps the bracket.
    const Grammar::ConstructionMatch m{"てしまった", "completive", "～てしまう (completive)", "", 2, 7};
    const auto model = buildWordCardModel("食べてしまった", "食べる", "たべる", "to eat", {m}, "past");
    ASSERT_EQ(model.constructions.size(), 1u);
    EXPECT_EQ(model.constructions[0].label, "completive");
}

TEST(WordCardModel, UninflectedWordIgnoresTheLabel)
{
    // No tail, nothing to bracket, whatever the analyzer said.
    const auto model = buildWordCardModel("食べる", "食べる", "たべる", "to eat", {}, "plain");
    EXPECT_TRUE(model.constructions.empty());
}

TEST(CardText, PrefixAndCountAreCodepointBased)
{
    EXPECT_EQ(cardCodepointCount("食べません"), 5u);
    EXPECT_EQ(cardUtf8Prefix("食べません", 2), "食べ");
    EXPECT_EQ(cardUtf8Prefix("食べません", 99), "食べません");
    EXPECT_EQ(cardUtf8Prefix("", 3), "");
}

TEST(WordCardModel, KanjiTabListsTheKanjiOfWhatIsShown)
{
    const uint32_t hagi = 0x8429;  // 萩
    const uint32_t shoku = 0x98DF; // 食
    // Looked up in kana: the kanji of the spelling the card shows, お萩,
    // and not 御 from the other spelling 御萩, which is never passed.
    EXPECT_EQ(KaiwaUI::cardKanji("\xE3\x81\x8A\xE3\x81\xAF\xE3\x81\x8E", "\xE3\x81\x8A\xE8\x90\xA9"),
              (std::vector<uint32_t>{hagi}));
    // Looked up with kanji: those, and the shown spelling adds nothing.
    EXPECT_EQ(KaiwaUI::cardKanji("\xE9\xA3\x9F\xE3\x81\xB9\xE3\x82\x8B", "\xE8\x90\xA9"),
              (std::vector<uint32_t>{shoku}));
    // A word with no kanji anywhere: nothing to list.
    EXPECT_TRUE(KaiwaUI::cardKanji("\xE3\x81\x93\xE3\x82\x8C", "").empty());
    // Full-width punctuation and half-width katakana are not kanji.
    EXPECT_TRUE(KaiwaUI::cardKanji("\xEF\xBC\x81\xEF\xBD\xB1", "").empty());
    // Each kanji once, in order.
    EXPECT_EQ(KaiwaUI::cardKanji("\xE9\xA3\x9F\xE8\x90\xA9\xE9\xA3\x9F", ""), (std::vector<uint32_t>{shoku, hagi}));
}
} // anonymous namespace
