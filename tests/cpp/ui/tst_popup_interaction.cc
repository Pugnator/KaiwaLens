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
    EXPECT_EQ(onHover(kChainDisplay, 5, teimasuSpan(), "something else").action,
              Action::LookupExact);
  }

  TEST(PopupInteraction, HoverOverSeparatorDoesNothing)
  {
    EXPECT_EQ(onHover(L"AA  BB", 3, {}, "").action, Action::None);
  }

  // ── Keyboard ────────────────────────────────────────────────────────────

  TEST(PopupInteraction, EscapeDismissesInTwoStages)
  {
    // Card open → close just the card.
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/true, kChainRaw).action,
              Action::ReturnToResults);
    // Card closed → close everything.
    EXPECT_EQ(onKey(kVkEscape, /*inLookupMode=*/false, kChainRaw).action,
              Action::Dismiss);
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

  TEST(PopupInteraction, OtherKeysAreIgnored)
  {
    EXPECT_EQ(onKey(kVkA, false, kChainRaw).action, Action::None);
    EXPECT_EQ(onKey(kVkA, true, kChainRaw).action, Action::None);
  }
} // anonymous namespace
