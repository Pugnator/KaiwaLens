/**
 * @file tst_practice_words.cc
 * @brief The practice page's words do what they are on the page to do
 *        (spec 023, FR-014), checked against the dictionaries rather than
 *        trusted from a comment.
 *
 * Each line of the practice page was chosen to exercise a part of the word
 * card. If a dictionary update takes that property away, the tour would
 * light a part of the card that shows nothing - so the property is tested,
 * through the same lookups the card uses.
 *
 * This test earned its keep before the page shipped: its first run showed
 * the card drew NO pitch line for 橋. The accent lookup took the first
 * UniDic row by ID - the suffix 橋 read キョウ, accent "*" - while the card
 * showed はし. Fixed by matching the reading the card displays
 * (UniDicSearch::accent_type_by_surface).
 *
 * Needs a corpus; skips, saying so, without one.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hpp"

#include <dict_search.hpp>
#include <settings/manager.hpp>

#include <SQLiteCpp/SQLiteCpp.h>

#include <memory>
#include <string>

namespace
{
// UTF-8, as \x escapes (constitution, Line endings), the text beside each.
const std::string kHashiBridge = "\xE6\xA9\x8B";                                              // 橋
const std::string kHashiChopsticks = "\xE7\xAE\xB8";                                          // 箸
const std::string kHashiReading = "\xE3\x81\xAF\xE3\x81\x97";                                 // はし
const std::string kNihongo = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E";                          // 日本語
const std::string kArigatou = "\xE3\x81\x82\xE3\x82\x8A\xE3\x81\x8C\xE3\x81\xA8\xE3\x81\x86"; // ありがとう

class PracticeWords : public ::testing::Test
{
  protected:
    std::unique_ptr<Search::DictSearch> search;
};
} // namespace

// ──────────────────────────────────────────────────────────────────────
// 橋 and 箸: the same reading, told apart only by pitch. The card has to
// show both, and they have to differ - that is the lesson.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PracticeWords, BridgeAndChopsticksHaveDifferentPitchOnTheCard)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::UniDic);
    search = std::make_unique<Search::DictSearch>();
    ASSERT_TRUE(search->unidict);

    const std::string bridge = search->unidict->accent_type_by_surface(kHashiBridge, kHashiReading);
    const std::string chopsticks = search->unidict->accent_type_by_surface(kHashiChopsticks, kHashiReading);

    EXPECT_FALSE(bridge.empty()) << "the card would draw no pitch line for bridge";
    EXPECT_FALSE(chopsticks.empty()) << "the card would draw no pitch line for chopsticks";
    EXPECT_NE(bridge, chopsticks) << "the practice pair must differ in pitch, or it teaches nothing";
    // The standard Tokyo accents: bridge [2], chopsticks [1].
    EXPECT_EQ(bridge, "2");
    EXPECT_EQ(chopsticks, "1");
}

// ──────────────────────────────────────────────────────────────────────
// Without a reading, "*" - UniDic's "no data" - is never the answer when a
// real accent exists for the writing.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PracticeWords, NoDataIsNeverChosenOverARealAccent)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::UniDic);
    search = std::make_unique<Search::DictSearch>();
    ASSERT_TRUE(search->unidict);

    const std::string any = search->unidict->accent_type_by_surface(kHashiBridge);
    EXPECT_FALSE(any.empty());
    EXPECT_NE(any, "*");
}

// ──────────────────────────────────────────────────────────────────────
// A reading that belongs to none of the writing's entries gets NO accent:
// a wrong contour teaches something false; no contour teaches nothing.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PracticeWords, AReadingTheWritingDoesNotHaveGetsNoAccent)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::UniDic);
    search = std::make_unique<Search::DictSearch>();
    ASSERT_TRUE(search->unidict);

    EXPECT_TRUE(search->unidict->accent_type_by_surface(kHashiBridge, kArigatou).empty());
}

// ──────────────────────────────────────────────────────────────────────
// 日本語 is there for its kanji and its example sentences; ありがとう for
// being written in kana. Both must be words the dictionaries know.
// ──────────────────────────────────────────────────────────────────────
TEST_F(PracticeWords, TheOtherLinesHaveWhatTheyAreThereFor)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Tatoeba);
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);

    SQLite::Statement examples(db, "SELECT COUNT(*) FROM TatoebaIndices WHERE plain_form = ?;");
    examples.bind(1, kNihongo);
    ASSERT_TRUE(examples.executeStep());
    EXPECT_GT(examples.getColumn(0).getInt(), 0) << "no example sentences for the example-sentence word";

    SQLite::Statement kana(db, "SELECT COUNT(*) FROM ReadElement WHERE reb = ?;");
    kana.bind(1, kArigatou);
    ASSERT_TRUE(kana.executeStep());
    EXPECT_GT(kana.getColumn(0).getInt(), 0) << "the kana-only word is not in the dictionary";
}
