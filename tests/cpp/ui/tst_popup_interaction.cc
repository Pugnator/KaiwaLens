/**
 * @file tst_popup_interaction.cc
 * @brief The popups' interaction policy, by word (spec 025 T021).
 *
 * The same rules the character-position policy had, stated on words: a
 * construction wins over the word inside it, punctuation is never looked
 * up, a click scans from the word through the rest of the line with the
 * word as fallback, a hover is debounced on the word, Space steps over
 * words and skips what is not one, Escape has two stages.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "popup_interaction.hh"

#include <string>
#include <vector>

namespace
{
using namespace PopupInteraction;

// 向い て い ます 。 - the chain the tokenizer cuts 向いています into,
// with a full stop after it.
std::vector<Word> chain()
{
    return {{"向い", true, -1}, {"て", true, -1}, {"い", true, -1}, {"ます", true, -1}, {"。", false, -1}};
}

/// The same chain with ています marked as construction span 0.
std::vector<Word> chainWithTeimasu()
{
    auto words = chain();
    words[1].span = 0;
    words[2].span = 0;
    words[3].span = 0;
    return words;
}

const std::vector<std::string> kTeimasu = {"ています"};

TEST(PopupInteraction, ClickOnAWordScansTheChain)
{
    const auto decision = onClick(chain(), 0, {});
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.payload, "向いています。");
    EXPECT_EQ(decision.fallback, "向い");
    EXPECT_EQ(decision.identity, "向い");
}

TEST(PopupInteraction, ClickOnALaterWordScansFromThere)
{
    const auto decision = onClick(chain(), 3, {});
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.payload, "ます。");
    EXPECT_EQ(decision.fallback, "ます");
}

TEST(PopupInteraction, ClickInsideAConstructionLooksUpThePattern)
{
    const auto decision = onClick(chainWithTeimasu(), 2, kTeimasu);
    EXPECT_EQ(decision.action, Action::LookupExact);
    EXPECT_EQ(decision.payload, "ています");
    EXPECT_EQ(decision.identity, "ています");
}

TEST(PopupInteraction, ConstructionWinsOverTheWordAtTheSamePlace)
{
    EXPECT_EQ(onClick(chain(), 1, {}).action, Action::ScanFrom);
    EXPECT_EQ(onClick(chainWithTeimasu(), 1, kTeimasu).action, Action::LookupExact);
}

TEST(PopupInteraction, ClickOutsideTheConstructionFallsBackToTheWord)
{
    const auto decision = onClick(chainWithTeimasu(), 0, kTeimasu);
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.fallback, "向い");
}

// The field report of 2026-09-29: the scanner makes 聞いておいてください one
// popup word, and ～ておく (ておいて) sits inside it. Looking up ておいて found
// no entry and fell back to て, 手 "hand". The word is bigger than the
// construction, so it scans from itself, to 聞く.
TEST(PopupInteraction, AWordLargerThanItsConstructionScans)
{
    std::vector<Word> words = {{"聞いておいてください", true, 0}, {"。", false, -1}};
    words[0].overhangs = true;
    const auto decision = onClick(words, 0, {"ておいて"});
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.payload, "聞いておいてください。");
    EXPECT_EQ(decision.fallback, "聞いておいてください");
    EXPECT_EQ(decision.identity, "聞いておいてください");
    EXPECT_EQ(onHover(words, 0, {"ておいて"}, "").action, Action::ScanFrom);
}

TEST(PopupInteraction, AnEmptyConstructionSurfaceIsIgnored)
{
    EXPECT_EQ(onClick(chainWithTeimasu(), 1, {""}).action, Action::ScanFrom);
    EXPECT_EQ(onClick(chainWithTeimasu(), 1, {}).action, Action::ScanFrom) << "a span with no surface listed";
}

TEST(PopupInteraction, PunctuationIsShownAndNeverLookedUp)
{
    EXPECT_EQ(onClick(chain(), 4, {}).action, Action::None);
    EXPECT_EQ(onHover(chain(), 4, {}, "").action, Action::None);
    EXPECT_EQ(onClick(chain(), 3, {}).action, Action::ScanFrom) << "the word before it still looks up";
}

TEST(PopupInteraction, OutOfRangeDoesNothing)
{
    EXPECT_EQ(onClick(chain(), -1, {}).action, Action::None);
    EXPECT_EQ(onClick(chain(), 999, {}).action, Action::None);
    EXPECT_EQ(onClick({}, 0, {}).action, Action::None);
}

TEST(PopupInteraction, HoverFiresForANewWord)
{
    const auto decision = onHover(chain(), 0, {}, "");
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.identity, "向い");
}

TEST(PopupInteraction, HoverIsDebouncedOnTheWord)
{
    EXPECT_EQ(onHover(chain(), 0, {}, "向い").action, Action::None);
    EXPECT_EQ(onHover(chain(), 3, {}, "向い").action, Action::ScanFrom) << "another word fires";
}

TEST(PopupInteraction, HoverDebouncesConstructionsToo)
{
    EXPECT_EQ(onHover(chainWithTeimasu(), 2, kTeimasu, "ています").action, Action::None);
    EXPECT_EQ(onHover(chainWithTeimasu(), 2, kTeimasu, "something else").action, Action::LookupExact);
}

TEST(PopupInteraction, OnlyJapaneseIsAWord)
{
    EXPECT_TRUE(isWord("向い"));
    EXPECT_TRUE(isWord("ます"));
    EXPECT_TRUE(isWord("ワールド"));
    EXPECT_FALSE(isWord("。"));
    EXPECT_FALSE(isWord("(ANA)"));
    EXPECT_FALSE(isWord("2026"));
    EXPECT_FALSE(isWord(""));
}

TEST(PopupInteraction, SpaceStepsThroughWordsAcrossPopupsAndSkipsPunctuation)
{
    // Popup 0: word, punctuation, word. Popup 1: punctuation, word.
    const std::vector<std::vector<bool>> words = {{true, false, true}, {false, true}};
    WordPosition at = stepWord(words, {}, +1);
    EXPECT_EQ(at, (WordPosition{0, 0}));
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{0, 2})) << "the full stop is skipped";
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{1, 1})) << "into the next popup, past its punctuation";
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{0, 0})) << "and round";
}

TEST(PopupInteraction, ShiftSpaceStepsBack)
{
    const std::vector<std::vector<bool>> words = {{true, false, true}, {false, true}};
    EXPECT_EQ(stepWord(words, {}, -1), (WordPosition{1, 1})) << "from nowhere, back: the last word";
    EXPECT_EQ(stepWord(words, {1, 1}, -1), (WordPosition{0, 2}));
}

TEST(PopupInteraction, SteppingWithNoWordsGoesNowhere)
{
    EXPECT_FALSE(stepWord({}, {}, +1).valid());
    EXPECT_FALSE(stepWord({{false, false}}, {}, +1).valid());
}

TEST(PopupInteraction, EscapeDismissesInTwoStages)
{
    constexpr uint32_t kVkEscape = 0x1B;
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/true, "向いています").action, Action::ReturnToResults);
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/false, "向いています").action, Action::Dismiss);
}

TEST(PopupInteraction, EnterLooksUpTheWholeLine)
{
    constexpr uint32_t kVkReturn = 0x0D;
    const auto decision = onKey(kVkReturn, false, "向いています");
    EXPECT_EQ(decision.action, Action::LookupExact);
    EXPECT_EQ(decision.payload, "向いています");
    EXPECT_EQ(onKey(kVkReturn, false, "").action, Action::None);
}

TEST(PopupInteraction, OtherKeysAreIgnored)
{
    EXPECT_EQ(onKey(0x41, false, "向い").action, Action::None); // 'A'
}

} // namespace
