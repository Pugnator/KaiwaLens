/**
 * @file tst_word_card_model.cc
 * @brief Header model for the redesigned word card (issue #338).
 *
 * The mockup's example is the test: 食べません scanned, 食べる/たべる in the
 * dictionary, "negative" bracketed under the tail.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include <algorithm>

#include "word_card_model.hh"

namespace
{
using Grammar::ConstructionMatch;
using KaiwaUI::buildWordCardModel;
using KaiwaUI::cardCodepointCount;
using KaiwaUI::cardReadingLines;
using KaiwaUI::cardUtf8Prefix;

TEST(WordCardModel, ReadingsThatRenderAlikeMakeOneLine)
{
    // 気分がよくなる scanned; the entry 気分がいい reads きぶんがいい and
    // きぶんがよい. Over the scanned form only 気分 carries ruby, so both
    // readings render as the same line - and the card drew it twice
    // (field report, 2026-09-25).
    const auto lines = cardReadingLines("気分がよくなる", "気分がいい", {"きぶんがいい", "きぶんがよい"});
    ASSERT_EQ(lines.size(), 1u);
    ASSERT_FALSE(lines.front().empty());
    EXPECT_EQ(lines.front().front().text, "気分");
    EXPECT_EQ(lines.front().front().furigana, "きぶん");
}

TEST(WordCardModel, ReadingsThatRenderApartKeepTheirLines)
{
    // 行く reads いく and ゆく, and the ruby over 行 differs: two lines,
    // in the dictionary's order.
    const auto lines = cardReadingLines("行く", "行く", {"いく", "ゆく", "いく"});
    ASSERT_EQ(lines.size(), 2u);
    EXPECT_EQ(lines[0].front().furigana, "い");
    EXPECT_EQ(lines[1].front().furigana, "ゆ");
}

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

// ── The action row (spec 022, T030) ─────────────────────────────────────

using KaiwaUI::CardAction;
using KaiwaUI::cardActions;

const CardAction &actionOf(const std::vector<CardAction> &row, CardAction::Kind kind)
{
    const auto it = std::find_if(row.begin(), row.end(), [kind](const CardAction &a) { return a.kind == kind; });
    EXPECT_NE(it, row.end());
    return *it;
}

TEST(CardAction, AHiddenActionSaysWhy)
{
    // Every combination: nothing may be hidden without a reason, and
    // nothing shown carries one.
    for (const uint32_t entryId : {0u, 1234u})
    {
        for (const std::size_t constructions : {std::size_t{0}, std::size_t{2}})
        {
            for (const bool voice : {false, true})
            {
                for (const auto &action : cardActions({entryId, constructions, voice}))
                {
                    EXPECT_EQ(action.available, action.unavailableReason.empty())
                        << "kind " << static_cast<int32_t>(action.kind) << ", entry " << entryId;
                    EXPECT_TRUE(action.result.empty()) << "nothing has run yet";
                }
            }
        }
    }
}

TEST(CardAction, RelationshipsNeedOnlyAnEntry)
{
    EXPECT_TRUE(actionOf(cardActions({1234u, 0, false}), CardAction::Kind::Relationships).available);
    EXPECT_FALSE(actionOf(cardActions({0u, 3, true}), CardAction::Kind::Relationships).available);
    EXPECT_TRUE(actionOf(cardActions({1234u, 0, false}), CardAction::Kind::Save).available);
    EXPECT_FALSE(actionOf(cardActions({1234u, 0, false}), CardAction::Kind::Grammar).available);
    EXPECT_TRUE(actionOf(cardActions({1234u, 1, false}), CardAction::Kind::Grammar).available);
    EXPECT_FALSE(actionOf(cardActions({1234u, 1, false}), CardAction::Kind::Hear).available);
    EXPECT_TRUE(actionOf(cardActions({1234u, 1, true}), CardAction::Kind::Hear).available);
}

TEST(CardAction, NoRelationshipsIsStatedNotAnEmptyList)
{
    const auto none = KaiwaUI::relationshipsView({});
    EXPECT_TRUE(none.sections.empty());
    EXPECT_EQ(none.statementKey, "card.relations.none");

    // An entry whose lists hold only blanks has nothing either.
    const auto blanks = KaiwaUI::relationshipsView({{{"", "a meaning"}}, {}, {{"", ""}}});
    EXPECT_TRUE(blanks.sections.empty());
    EXPECT_FALSE(blanks.statementKey.empty());
}

TEST(CardAction, RelationshipSectionsAreLabelledOrderedAndCut)
{
    const std::string kyuu = "\xE4\xB9\x9D";  // 九
    const std::string kyuu2 = "\xE6\x97\xA7"; // 旧
    const std::string kiken = "\xE5\x8D\xB1\xE9\x99\xBA";
    // No opposite recorded: its section is left out, not shown empty.
    const KaiwaUI::RelatedWord nine{kyuu, "nine"};
    const KaiwaUI::RelatedWord old{kyuu2, "old"};
    const KaiwaUI::RelatedWord danger{kiken, "danger"};
    const KaiwaUI::RelatedWord a{"a", ""};
    const auto view =
        KaiwaUI::relationshipsView({{nine, old, {kyuu, "a second nine"}}, {}, {danger, a, {"b", ""}, {"c", ""}}}, 2);
    ASSERT_EQ(view.sections.size(), 2u);
    EXPECT_TRUE(view.statementKey.empty());
    EXPECT_EQ(view.sections[0].labelKey, "card.relations.sounds_like");
    EXPECT_EQ(view.sections[0].words, (std::vector<KaiwaUI::RelatedWord>{nine, old})) << "first spelling wins";
    EXPECT_EQ(view.sections[1].labelKey, "card.relations.family");
    EXPECT_EQ(view.sections[1].words, (std::vector<KaiwaUI::RelatedWord>{danger, a}));
}
} // anonymous namespace
