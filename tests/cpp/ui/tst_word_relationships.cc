/**
 * @file tst_word_relationships.cc
 * @brief The card's relationships and its Save (spec 022, US3: T033, T034).
 *
 * WordRelationships runs against the real corpus and skips without JMdict.
 * What it proves beyond the queries themselves (tst_jmdict_relationships.cc
 * covers those): the card gets its answers from a Search::DictSearch and
 * nothing else - no Kotoba engine is built anywhere in this file, and
 * gatherRelationships has no way to be handed one.
 *
 * FlashcardSave covers the decisions a save makes without Anki: which field
 * gets what, and what the card says for each outcome.
 */

#include "kaiwalens.hpp"
#include "../dict_requirements.hpp"

#include "flashcard_save.hpp"
#include "word_relationships.hpp"

#include <nihongo/anki/ac_types.h>

#include <gtest/gtest.h>

#include <algorithm>

namespace
{

/// The entry for @p word on @p list, or nullptr.
const KaiwaUI::RelatedWord *find(const std::vector<KaiwaUI::RelatedWord> &list, const std::string &word)
{
    const auto it = std::find_if(list.begin(), list.end(), [&word](const auto &r) { return r.word == word; });
    return it == list.end() ? nullptr : &*it;
}

class WordRelationships : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        search = std::make_unique<Search::DictSearch>();
    }
    Search::DictSearch::Ptr search;

    uint32_t idOf(const char *kanji)
    {
        const auto ids = search->jmdict->id_by_kanji(kanji);
        return ids.empty() ? 0u : ids.front();
    }
};

TEST_F(WordRelationships, SoundsLikeComesFromTheSearchLayer)
{
    const std::string kyuu = "\xE6\x80\xA5";                         // 急
    const std::string kana = "\xE3\x81\x8D\xE3\x82\x85\xE3\x81\x86"; // きゅう
    const uint32_t id = idOf(kyuu.c_str());
    ASSERT_NE(id, 0u);

    const auto relations = KaiwaUI::gatherRelationships(*search, id, kana, kyuu);
    const auto *nine = find(relations.soundsLike, "\xE4\xB9\x9D");
    ASSERT_NE(nine, nullptr) << "nine sounds like hurry";
    EXPECT_NE(nine->meaning.find("nine"), std::string::npos) << "and says it means nine: " << nine->meaning; //-V522
    EXPECT_EQ(nine->reading, kana) << "its reading, for the hover";
    EXPECT_EQ(find(relations.soundsLike, kyuu), nullptr) << "a word is not its own homophone";
    EXPECT_LE(relations.soundsLike.size(), 8u);
}

TEST_F(WordRelationships, TheRecordedOpposite)
{
    const std::string anzen = "\xE5\xAE\x89\xE5\x85\xA8"; // 安全
    const uint32_t id = idOf(anzen.c_str());
    ASSERT_NE(id, 0u);
    const auto relations =
        KaiwaUI::gatherRelationships(*search, id, "\xE3\x81\x82\xE3\x82\x93\xE3\x81\x9C\xE3\x82\x93", anzen);
    const auto *danger = find(relations.opposite, "\xE5\x8D\xB1\xE9\x99\xBA"); // 危険
    ASSERT_NE(danger, nullptr);
    EXPECT_FALSE(danger->meaning.empty()) << "the opposite comes with its meaning too"; //-V522
}

TEST_F(WordRelationships, AnUnknownWordHasNothingAndTheCardSaysSo)
{
    const auto relations = KaiwaUI::gatherRelationships(*search, 0, "", "");
    EXPECT_TRUE(relations.soundsLike.empty());
    EXPECT_TRUE(relations.opposite.empty());
    EXPECT_TRUE(relations.family.empty());
    EXPECT_EQ(KaiwaUI::relationshipsView(relations).statementKey, "card.relations.none");
}

// ── Save ────────────────────────────────────────────────────────────────

using namespace KaiwaUI::Flashcards;

TEST(FlashcardSave, AJapaneseNoteTypeIsUsedByName)
{
    const auto plan = planNoteFields({"SentenceJa", "meaning", "Expression", "Reading"});
    EXPECT_EQ(plan.surfaceField, "Expression");
    EXPECT_EQ(plan.readingField, "Reading");
    EXPECT_EQ(plan.meaningField, "meaning");
}

TEST(FlashcardSave, AStockBasicTakesTheWordFrontAndTheRestBack)
{
    const auto plan = planNoteFields({"Front", "Back"});
    EXPECT_EQ(plan.surfaceField, "Front");
    EXPECT_EQ(plan.meaningField, "Back");
    EXPECT_TRUE(plan.readingField.empty()) << "the reading joins the meaning on the back";

    const auto one = planNoteFields({"Text"});
    EXPECT_EQ(one.surfaceField, "Text");
    EXPECT_EQ(one.meaningField, "Text");

    EXPECT_TRUE(planNoteFields({}).surfaceField.empty()) << "no note type, nothing to fill";
}

TEST(FlashcardSave, EveryOutcomeIsSaidAndOnlySuccessMarksTheWord)
{
    EXPECT_EQ(outcomeFromAnki(AC_OK), SaveOutcome::Saved);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_DUPLICATE), SaveOutcome::AlreadySaved);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_CONNECTION), SaveOutcome::Unreachable);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_TIMEOUT), SaveOutcome::Unreachable);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_VERSION), SaveOutcome::OldAnkiConnect);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_ANKI), SaveOutcome::Refused);
    EXPECT_EQ(outcomeFromAnki(AC_ERR_DB), SaveOutcome::Failed);

    for (const auto outcome :
         {SaveOutcome::Saved, SaveOutcome::AlreadySaved, SaveOutcome::Unreachable, SaveOutcome::OldAnkiConnect,
          SaveOutcome::NoNoteType, SaveOutcome::Refused, SaveOutcome::Failed})
    {
        EXPECT_EQ(std::string(outcomeKey(outcome)).rfind("card.save.", 0), 0u);
        EXPECT_EQ(isInFlashcards(outcome), outcome == SaveOutcome::Saved || outcome == SaveOutcome::AlreadySaved);
    }
}

} // namespace
