/**
 * @file tst_word_relationships.cc
 * @brief The card's relationships and its Save (spec 022, US3: T033, T034).
 *
 * WordRelationships runs against the real corpus and skips without JMdict.
 * What it proves beyond the queries themselves (tst_jmdict_relationships.cc
 * covers those): the card gets its answers from a Search::DictSearch and
 * nothing else, and gatherRelationships has no way to be handed anything
 * more.
 *
 * FlashcardSave covers the decisions a save makes without Anki: which field
 * gets what, and what the card says for each outcome.
 */

#include "kaiwalens.hh"
#include "../dict_requirements.hh"

#include "flashcard_save.hh"
#include "word_relationships.hh"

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

TEST(FlashcardSave, TheKaiwaLensNoteTypeGetsEveryField)
{
    const auto plan = planNoteFields(
        {"Expression", "Reading", "Furigana", "Meaning", "SentenceJa", "SentenceEn", "Level", "PartOfSpeech"});
    EXPECT_EQ(plan.furiganaField, "Furigana");
    EXPECT_EQ(plan.sentenceField, "SentenceJa");
    EXPECT_EQ(plan.translationField, "SentenceEn");
    EXPECT_EQ(plan.levelField, "Level");
    EXPECT_EQ(plan.partOfSpeechField, "PartOfSpeech");

    Note note{"天気予報", "てんきよほう", "weather forecast"};
    note.senses = {{"weather forecast", "weather report"}};
    note.sentence = "天気予報によると、明日は雨が降るそうだ。";
    note.translation = "According to the weather forecast, it will rain tomorrow.";
    note.jlptLevel = 4;
    note.partOfSpeech = "Noun";
    const NoteText text = composeNote(note, plan, {true, true, "kaiwalens"});
    EXPECT_EQ(text.surface, "天気予報");
    EXPECT_EQ(text.reading, "てんきよほう");
    EXPECT_EQ(text.furigana, "天気予報[てんきよほう]");
    EXPECT_EQ(text.meaning, "weather forecast; weather report");
    EXPECT_EQ(text.sentence, "<span class=\"kl-mark\">天気予報</span>によると、明日は雨が降るそうだ。");
    EXPECT_EQ(text.translation, "According to the weather forecast, it will rain tomorrow.");
    EXPECT_EQ(text.level, "N4");
    EXPECT_EQ(text.partOfSpeech, "Noun");
    EXPECT_EQ(text.tags, "N4 kaiwalens::pos-noun");
}

TEST(FlashcardSave, ABasicBackHoldsTheReadingMeaningAndExample)
{
    Note note{"降る", "ふる", "to fall"};
    note.scanned = "降っ";
    note.sentence = "雨が降った。";
    note.translation = "It rained.";
    note.jlptLevel = 5;
    const NoteText text = composeNote(note, planNoteFields({"Front", "Back"}), {false, false, "kaiwalens"});
    EXPECT_EQ(text.surface, "降る");
    EXPECT_EQ(text.meaning, "ふる<br>to fall<br><br>雨が<span class=\"kl-mark\">降っ</span>た。<br>It rained.");
    EXPECT_TRUE(text.reading.empty());
    EXPECT_TRUE(text.furigana.empty()) << "Basic has nowhere to show it";
    EXPECT_TRUE(text.level.empty());
    EXPECT_TRUE(text.tags.empty()) << "tagging is off";
}

TEST(FlashcardSave, AMeaningIsTextNotMarkup)
{
    Note note{"記号", "きごう", "symbol <sign>"};
    const NoteText text = composeNote(note, planNoteFields({"Expression", "Meaning"}), {});
    EXPECT_EQ(text.meaning, "きごう<br>symbol &lt;sign&gt;");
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
