/**
 * @file tst_popup_interaction.cc
 * @brief Tests for OCR popup interaction policy (PopupInteraction).
 *
 * Every branch here corresponds to behaviour that previously could only be
 * checked by clicking a live popup:
 *   - #277  clicking a word must actually request a lookup
 *   - #271  clicking inside a construction explains the pattern, not a morpheme
 *   - #286  a click on a verb fragment scans the chain (向い → 向いています)
 *   - #278  ESC dismisses in two stages
 */

#include <gtest/gtest.h>

#include "popup_interaction.hpp"

#include <string>
#include <vector>

namespace
{
using namespace PopupInteraction;

// Display text as the popup builds it: tokens separated by spaces.
// "向い て い ます" — 向い(0-1) ' '(2) て(3) ' '(4) い(5) ' '(6) ます(7-8)
const std::wstring kChainDisplay = L"向い て い ます";
const std::string kChainRaw = "向いています";
const std::string kFirstToken = "向い";

// Construction span covering "て い ます" → surface ています
std::vector<Span> teimasuSpan()
{
    return {Span{3, static_cast<int>(kChainDisplay.size()), "ています"}};
}

constexpr unsigned kVkEscape = 0x1B;
constexpr unsigned kVkReturn = 0x0D;
constexpr unsigned kVkA = 0x41;

// ── Clicking ────────────────────────────────────────────────────────────

TEST(PopupInteraction, ClickOnTokenScansTheChain)
{
    // Clicking the leading fragment must scan the whole tail, so the
    // deinflector can resolve 向いています rather than 向い alone.
    const auto decision = onClick(kChainDisplay, 0, {});
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.payload, kChainRaw);
    EXPECT_EQ(decision.fallback, kFirstToken);
}

TEST(PopupInteraction, ClickMidTokenBehavesLikeClickAtStart)
{
    const auto atStart = onClick(kChainDisplay, 0, {});
    const auto midToken = onClick(kChainDisplay, 1, {});
    EXPECT_EQ(midToken.action, atStart.action);
    EXPECT_EQ(midToken.payload, atStart.payload);
    EXPECT_EQ(midToken.fallback, atStart.fallback);
}

TEST(PopupInteraction, ClickOnLaterTokenScansFromThere)
{
    // Clicking て scans "ています" — the auxiliary itself remains reachable.
    const auto decision = onClick(kChainDisplay, 3, {});
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.payload, "ています");
    EXPECT_EQ(decision.fallback, "て");
}

TEST(PopupInteraction, ClickInsideConstructionLooksUpThePattern)
{
    const auto decision = onClick(kChainDisplay, 5, teimasuSpan());
    EXPECT_EQ(decision.action, Action::LookupExact);
    EXPECT_EQ(decision.payload, "ています");
}

TEST(PopupInteraction, ConstructionWinsOverTokenAtSamePosition)
{
    const int index = 3; // inside both the て token and the construction span
    EXPECT_EQ(onClick(kChainDisplay, index, {}).action, Action::ScanFrom);
    EXPECT_EQ(onClick(kChainDisplay, index, teimasuSpan()).action, Action::LookupExact);
}

TEST(PopupInteraction, ClickOutsideConstructionFallsBackToToken)
{
    // Index 0 is before the span (which starts at 3).
    const auto decision = onClick(kChainDisplay, 0, teimasuSpan());
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.fallback, kFirstToken);
}

TEST(PopupInteraction, ClickOnSeparatorDoesNothing)
{
    // Double space leaves an index that belongs to no token.
    const std::wstring display = L"AA  BB";
    EXPECT_EQ(onClick(display, 3, {}).action, Action::None);
}

TEST(PopupInteraction, ClickOutOfRangeDoesNothing)
{
    EXPECT_EQ(onClick(kChainDisplay, -1, {}).action, Action::None);
    EXPECT_EQ(onClick(kChainDisplay, 999, {}).action, Action::None);
    EXPECT_EQ(onClick(L"", 0, {}).action, Action::None);
}

TEST(PopupInteraction, EmptyConstructionSurfaceIsIgnored)
{
    // A malformed span must not swallow the click.
    const std::vector<Span> broken{Span{0, 5, ""}};
    EXPECT_EQ(onClick(kChainDisplay, 1, broken).action, Action::ScanFrom);
}

// ── Hovering (debounce) ─────────────────────────────────────────────────

TEST(PopupInteraction, HoverFiresForANewWord)
{
    const auto decision = onHover(kChainDisplay, 0, {}, "");
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.fallback, kFirstToken);
}

TEST(PopupInteraction, HoverIsDebouncedWithinTheSameWord)
{
    // Already showing 向い — moving within it must not re-issue.
    EXPECT_EQ(onHover(kChainDisplay, 0, {}, kFirstToken).action, Action::None);
    EXPECT_EQ(onHover(kChainDisplay, 1, {}, kFirstToken).action, Action::None);
}

TEST(PopupInteraction, HoverFiresWhenMovingToAnotherWord)
{
    const auto decision = onHover(kChainDisplay, 3, {}, kFirstToken);
    EXPECT_EQ(decision.action, Action::ScanFrom);
    EXPECT_EQ(decision.fallback, "て");
}

TEST(PopupInteraction, HoverDebouncesConstructionsToo)
{
    EXPECT_EQ(onHover(kChainDisplay, 5, teimasuSpan(), "ています").action, Action::None);
    EXPECT_EQ(onHover(kChainDisplay, 5, teimasuSpan(), "something else").action, Action::LookupExact);
}

TEST(PopupInteraction, HoverOverSeparatorDoesNothing)
{
    EXPECT_EQ(onHover(L"AA  BB", 3, {}, "").action, Action::None);
}

// ── Keyboard ────────────────────────────────────────────────────────────

TEST(PopupInteraction, EscapeDismissesInTwoStages)
{
    // Card open → close just the card.
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/true, kChainRaw).action, Action::ReturnToResults);
    // Card closed → close everything.
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/false, kChainRaw).action, Action::Dismiss);
}

TEST(PopupInteraction, EnterLooksUpTheWholeLine)
{
    const auto decision = onKey(kVkReturn, false, kChainRaw);
    EXPECT_EQ(decision.action, Action::LookupExact);
    EXPECT_EQ(decision.payload, kChainRaw);
}

TEST(PopupInteraction, EnterOnEmptyLineDoesNothing)
{
    EXPECT_EQ(onKey(kVkReturn, false, "").action, Action::None);
}

// ── Punctuation is shown, never looked up ───────────────────────────────
TEST(PopupInteraction, PunctuationIsNotAWord)
{
    EXPECT_FALSE(isWord(L"\u3001")) << "the ideographic comma";
    EXPECT_FALSE(isWord(L"\u3002")) << "the ideographic full stop";
    EXPECT_FALSE(isWord(L"\u300C\u300D")) << "corner brackets";
    EXPECT_FALSE(isWord(L"\uFF01")) << "a full-width exclamation mark";
    EXPECT_FALSE(isWord(L"\u30FB")) << "the katakana middle dot";
    EXPECT_FALSE(isWord(L"...!?"));
    EXPECT_FALSE(isWord(L""));
    EXPECT_TRUE(isWord(L"\u5411\u3044")) << "a kanji and kana";
    EXPECT_TRUE(isWord(L"\u30C6\u30EC\u30D3")) << "katakana";
    EXPECT_TRUE(isWord(L"\u3005")) << "the iteration mark";
    EXPECT_TRUE(isWord(L"\U00020B9F")) << "a kanji beyond U+FFFF, as a surrogate pair";
    EXPECT_TRUE(isWord(L"\u3002\u5411")) << "a word with punctuation stuck to it";
}

// Field report, 2026-09-24: "(ANA) (" in a subtitle opened a card that
// could only say no entry was found. What is not Japanese is not looked up.
TEST(PopupInteraction, OnlyJapaneseIsAWord)
{
    EXPECT_FALSE(isWord(L"(ANA)"));
    EXPECT_FALSE(isWord(L"NHK"));
    EXPECT_FALSE(isWord(L"\uFF2E\uFF28\uFF2B")) << "full-width letters";
    EXPECT_FALSE(isWord(L"\uFF12\uFF10")) << "full-width digits";
    EXPECT_FALSE(isWord(L"120/120"));
    EXPECT_FALSE(isWord(L"\u041C\u0438\u0440")) << "Cyrillic";
    EXPECT_FALSE(isWord(L"\U0001F600")) << "an emoji is a surrogate pair too";
    EXPECT_TRUE(isWord(L"NHK\u306E")) << "Latin with kana attached is Japanese";
}

TEST(PopupInteraction, ClickAndHoverOnPunctuationDoNothing)
{
    // "向い 。 て": 向い(0-1) ' '(2) 。(3) ' '(4) て(5)
    const std::wstring display = L"\u5411\u3044 \u3002 \u3066";
    EXPECT_EQ(onClick(display, 3, {}).action, Action::None);
    EXPECT_EQ(onHover(display, 3, {}, "").action, Action::None);
    EXPECT_EQ(onClick(display, 0, {}).action, Action::ScanFrom) << "the word before it still looks up";
    // With ranges, as the popups carry them.
    const std::vector<std::pair<int, int>> tokens{{0, 2}, {3, 4}, {5, 6}};
    EXPECT_EQ(onClick(display, 3, {}, tokens).action, Action::None);
}

TEST(PopupInteraction, TouchingTokensLookUpTheTokenThatStartsThere)
{
    // The popups' display has no separators: "向い。て" is 向い(0-2),
    // 。(2-3), て(3-4). Space asks at each token's first glyph; it got
    // the token before - the previous word, or the full stop, which is
    // not looked up, so stepping stuck there (field report).
    const std::wstring display = L"\u5411\u3044\u3002\u3066";
    const std::vector<std::pair<int, int>> tokens{{0, 2}, {2, 3}, {3, 4}};
    const auto first = onClick(display, 0, {}, tokens);
    EXPECT_EQ(first.fallback, "\xE5\x90\x91\xE3\x81\x84"); // 向い
    EXPECT_EQ(onClick(display, 2, {}, tokens).action, Action::None) << "the full stop itself";
    const auto after = onClick(display, 3, {}, tokens);
    EXPECT_EQ(after.action, Action::ScanFrom) << "the word after the full stop, not the full stop";
    EXPECT_EQ(after.fallback, "\xE3\x81\xA6"); // て
}

// ── Space steps through the words ───────────────────────────────────────
TEST(PopupInteraction, SpaceStepsThroughWordsAcrossPopupsAndSkipsPunctuation)
{
    // Popup 0: word, punctuation, word. Popup 1: punctuation, word.
    const std::vector<std::vector<bool>> words{{true, false, true}, {false, true}};
    WordPosition at = stepWord(words, {}, +1);
    EXPECT_EQ(at, (WordPosition{0, 0})) << "from nowhere: the first word";
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{0, 2})) << "the comma between is skipped";
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{1, 1})) << "on into the next popup, past its punctuation";
    at = stepWord(words, at, +1);
    EXPECT_EQ(at, (WordPosition{0, 0})) << "round to the start";
}

TEST(PopupInteraction, ShiftSpaceStepsBack)
{
    const std::vector<std::vector<bool>> words{{true, false, true}, {false, true}};
    EXPECT_EQ(stepWord(words, {}, -1), (WordPosition{1, 1})) << "from nowhere, back: the last word";
    EXPECT_EQ(stepWord(words, {1, 1}, -1), (WordPosition{0, 2}));
    EXPECT_EQ(stepWord(words, {0, 0}, -1), (WordPosition{1, 1})) << "round to the end";
    EXPECT_EQ(stepWord(words, {0, 1}, +1), (WordPosition{0, 2})) << "from a punctuation mark too";
}

TEST(PopupInteraction, SteppingWithNoWordsGoesNowhere)
{
    EXPECT_FALSE(stepWord({}, {}, +1).valid());
    EXPECT_FALSE(stepWord({{false, false}, {}}, {}, +1).valid());
    EXPECT_EQ(stepWord({{true}}, {0, 0}, +1), (WordPosition{0, 0})) << "one word: it stays";
}

TEST(PopupInteraction, OtherKeysAreIgnored)
{
    EXPECT_EQ(onKey(kVkA, false, kChainRaw).action, Action::None);
    EXPECT_EQ(onKey(kVkA, true, kChainRaw).action, Action::None);
}
} // anonymous namespace
