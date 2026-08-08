/**
 * @file tst_popup_text.cc
 * @brief Unit tests for OCR popup text geometry (PopupText).
 *
 * This is the "UI logic without a UI" layer: what the user is pointing at and
 * where a highlight lands. Every case here corresponds to behaviour that was
 * previously only reachable by clicking a live popup — span mapping across
 * inserted separators (#271), token boundaries behind click/hover (#277), and
 * vertical text layout.
 */

#include <gtest/gtest.h>

#include "popup_text.hpp"

#include <string>

namespace
{
  using namespace PopupText;

  // UTF-8 literals via explicit bytes: the file is UTF-8 and GCC treats plain
  // literals as such, but being explicit keeps intent readable in failures.
  const std::string kMuku = "\xe5\x90\x91";               // 向
  const std::string kNekoWaGairaishu = "\xe7\x8c\xab";    // 猫

  TEST(PopupText, Utf8CharCountHandlesAllLengths)
  {
    EXPECT_EQ(utf8CharCount(""), 0);
    EXPECT_EQ(utf8CharCount("abc"), 3);
    EXPECT_EQ(utf8CharCount(kMuku.c_str()), 1);                  // 3-byte kanji
    EXPECT_EQ(utf8CharCount("\xe3\x81\x82\xe3\x81\x84"), 2);     // あい
    EXPECT_EQ(utf8CharCount("\xf0\x9f\x8d\xa3"), 1);             // 🍣 (4-byte)
    EXPECT_EQ(utf8CharCount(nullptr), 0);
  }

  TEST(PopupText, VerticalizeSplitsPerCodepoint)
  {
    // 猫は → one codepoint per line, not per byte.
    const std::string input = "\xe7\x8c\xab\xe3\x81\xaf";
    const std::string expected = "\xe7\x8c\xab\n\xe3\x81\xaf";
    EXPECT_EQ(verticalize(input), expected);
    EXPECT_EQ(verticalize(""), "");
    EXPECT_EQ(verticalize("ab"), "a\nb");
  }

  TEST(PopupText, RoundTripsUtf8AndWide)
  {
    const std::string original = "\xe5\x90\x91\xe3\x81\x84\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99"; // 向いています
    EXPECT_EQ(wideToUtf8(utf8ToWide(original)), original);
    EXPECT_TRUE(utf8ToWide("").empty());
    EXPECT_TRUE(wideToUtf8(L"").empty());
  }

  // ── Token boundaries: the logic behind click/hover word selection ────────

  TEST(PopupText, TokenBoundsInsideToken)
  {
    const std::wstring display = L"AAA BBB CCC";
    EXPECT_EQ(tokenBoundsAt(display, 0), std::make_pair(0, 3));
    EXPECT_EQ(tokenBoundsAt(display, 1), std::make_pair(0, 3));
    EXPECT_EQ(tokenBoundsAt(display, 5), std::make_pair(4, 7));
    EXPECT_EQ(tokenBoundsAt(display, 10), std::make_pair(8, 11));
  }

  TEST(PopupText, TokenBoundsAtTokenEdges)
  {
    const std::wstring display = L"AA BB";
    // Index at the end of a token still resolves to that token.
    EXPECT_EQ(tokenBoundsAt(display, 2), std::make_pair(0, 2));
    // Index at the start of the next token resolves forward.
    EXPECT_EQ(tokenBoundsAt(display, 3), std::make_pair(3, 5));
    // Past the end is valid (caret position) and picks the last token.
    EXPECT_EQ(tokenBoundsAt(display, 5), std::make_pair(3, 5));
  }

  TEST(PopupText, TokenBoundsRejectsSeparatorAndOutOfRange)
  {
    const std::wstring display = L"AA  BB"; // double space → index 3 is between separators
    EXPECT_EQ(tokenBoundsAt(display, 3), std::make_pair(-1, -1));
    EXPECT_EQ(tokenBoundsAt(display, -1), std::make_pair(-1, -1));
    EXPECT_EQ(tokenBoundsAt(display, 99), std::make_pair(-1, -1));
    EXPECT_EQ(tokenBoundsAt(L"", 0), std::make_pair(-1, -1));
  }

  TEST(PopupText, TokenBoundsWorksOnVerticalLayout)
  {
    // Verticalized display: every codepoint is its own line == its own token.
    const std::wstring display = L"A\nB\nC";
    EXPECT_EQ(tokenBoundsAt(display, 2), std::make_pair(2, 3));
  }

  // ── Span finding: construction underlining across inserted separators ────

  TEST(PopupText, FindSpanContiguous)
  {
    const std::wstring display = L"XXYYZZ";
    EXPECT_EQ(findSpan(display, L"YY"), std::make_pair(2, 4));
  }

  TEST(PopupText, FindSpanAcrossTokenSpaces)
  {
    // Real case: display is tokenized 向い|て|い|ます, the construction
    // surface ています is contiguous. The span must cover "て い ます".
    const std::wstring display = L"向い て い ます"; // 向い て い ます
    const std::wstring surface = L"ています";                // ています
    const auto span = findSpan(display, surface);
    ASSERT_NE(span.first, -1);
    // Starts at the て token, ends at the end of the string.
    EXPECT_EQ(span.first, 3);
    EXPECT_EQ(span.second, static_cast<int>(display.size()));
    // And stripping separators recovers exactly the surface.
    EXPECT_EQ(stripSeparators(display, span.first, span.second), surface);
  }

  TEST(PopupText, FindSpanAcrossVerticalNewlines)
  {
    const std::wstring display = L"て\nい\nま\nす"; // て\nい\nま\nす
    const std::wstring surface = L"ています";
    const auto span = findSpan(display, surface);
    ASSERT_NE(span.first, -1);
    EXPECT_EQ(span.first, 0);
    EXPECT_EQ(stripSeparators(display, span.first, span.second), surface);
  }

  TEST(PopupText, FindSpanNeverStartsOnSeparator)
  {
    // A span beginning in the gap would highlight a misleading range.
    const std::wstring display = L"AA BB";
    const auto span = findSpan(display, L"BB");
    ASSERT_NE(span.first, -1);
    EXPECT_EQ(span.first, 3); // not 2 (the space)
  }

  TEST(PopupText, FindSpanMissesReportSentinel)
  {
    EXPECT_EQ(findSpan(L"AABB", L"CC"), std::make_pair(-1, -1));
    EXPECT_EQ(findSpan(L"", L"AA"), std::make_pair(-1, -1));
    EXPECT_EQ(findSpan(L"AABB", L""), std::make_pair(-1, -1));
    // Partial match at the tail must not report a hit.
    EXPECT_EQ(findSpan(L"AAB", L"ABB"), std::make_pair(-1, -1));
  }

  TEST(PopupText, StripSeparatorsClampsRange)
  {
    const std::wstring display = L"A B C";
    EXPECT_EQ(stripSeparators(display, 0, 99), L"ABC");
    EXPECT_EQ(stripSeparators(display, -5, 3), L"AB");
    EXPECT_EQ(stripSeparators(display, 3, 3), L"");
  }
} // anonymous namespace
