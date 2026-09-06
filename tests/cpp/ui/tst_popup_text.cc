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
const std::string kMuku = "\xe5\x90\x91";            // 向
const std::string kNekoWaGairaishu = "\xe7\x8c\xab"; // 猫

TEST(PopupText, Utf8CharCountHandlesAllLengths)
{
    EXPECT_EQ(utf8CharCount(""), 0);
    EXPECT_EQ(utf8CharCount("abc"), 3);
    EXPECT_EQ(utf8CharCount(kMuku.c_str()), 1);              // 3-byte kanji
    EXPECT_EQ(utf8CharCount("\xe3\x81\x82\xe3\x81\x84"), 2); // あい
    EXPECT_EQ(utf8CharCount("\xf0\x9f\x8d\xa3"), 1);         // 🍣 (4-byte)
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
    const std::string original =
        "\xe5\x90\x91\xe3\x81\x84\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99"; // 向いています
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
    const std::wstring surface = L"ています";        // ています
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
/* ── Font sizing: the overlay is the size of the text underneath it ───────
 *
 * Field request (2026-09-06): mimic the original text size. The box a
 * recogniser returns IS the original glyph height, so the rule starts there
 * and shrinks only when the drawn string is too wide for it.
 *
 * A synthetic measurer - width proportional to height and to the character
 * count - because the arithmetic is what can be wrong here. What GDI reports
 * for a particular font is not this function's business, which is exactly why
 * the measurer is injected.
 */

/// A glyph `ratio` as wide as it is tall, on one line.
PopupText::MeasureAtHeight squareish(int chars, double ratio = 1.0)
{
    return [chars, ratio](int height) -> std::pair<int, int>
    { return {static_cast<int>(height * ratio * chars), height}; };
}

TEST(FitFontHeight, TextThatFitsKeepsTheBoxHeight)
{
    // Ten square glyphs in a box ten times as wide as it is tall: nothing
    // needs shrinking, and the overlay matches the original size exactly.
    EXPECT_EQ(PopupText::fitFontHeight(400, 40, squareish(10)), 40);
}

TEST(FitFontHeight, TooWideShrinksToFit)
{
    const int height = PopupText::fitFontHeight(200, 40, squareish(10));
    EXPECT_LE(height * 10, 200);
    EXPECT_GT(height, 8) << "shrunk further than it needed to";
    // The LARGEST that fits: one pixel more must overflow.
    EXPECT_GT((height + 1) * 10, 200);
}

TEST(FitFontHeight, NarrowGlyphsAreNotShrunkLikeSquareOnes)
{
    // The defect this replaced: the old rule divided the box width by the
    // character count assuming square glyphs, so a date or a Latin headline -
    // roughly half as wide per character - was sized as if it were CJK and
    // came out far too small.
    const int cjk = PopupText::fitFontHeight(200, 40, squareish(10, 1.0));
    const int latin = PopupText::fitFontHeight(200, 40, squareish(10, 0.5));
    EXPECT_GT(latin, cjk) << "narrower text should be allowed to be bigger";
    EXPECT_EQ(latin, 40) << "text that fits at the box height should not shrink at all";
}

TEST(FitFontHeight, SeparatorsCountBecauseTheyAreDrawn)
{
    // The display string carries a space between tokens ("日本 では オクラ"),
    // and the old rule sized from the raw text without them - which is how the
    // overlay came to overflow its own box. Same box, longer string, smaller
    // result.
    const int without = PopupText::fitFontHeight(200, 40, squareish(10));
    const int with = PopupText::fitFontHeight(200, 40, squareish(13));
    EXPECT_LT(with, without);
}

TEST(FitFontHeight, NeverGoesBelowTheReadableFloor)
{
    // A box that cannot hold its own text is better overflowing than
    // illegible.
    EXPECT_EQ(PopupText::fitFontHeight(60, 40, squareish(40), 8), 8);
}

TEST(FitFontHeight, DegenerateInputsDoNotCrash)
{
    EXPECT_EQ(PopupText::fitFontHeight(0, 0, squareish(4)), 8);
    EXPECT_EQ(PopupText::fitFontHeight(100, 20, nullptr), 8);
    // An empty string measures as nothing and may have the whole box.
    EXPECT_EQ(PopupText::fitFontHeight(100, 20, squareish(0)), 20);
}

TEST(FitFontHeight, VerticalTextIsLimitedByHeightToo)
{
    // Vertical text stacks one glyph per line, so the constraint is the box
    // height against the stack rather than the width.
    const auto stacked = [](int height) -> std::pair<int, int> { return {height, height * 8}; };
    const int fitted = PopupText::fitFontHeight(200, 200, stacked);
    EXPECT_LE(fitted * 8, 200);
    EXPECT_GT((fitted + 1) * 8, 200);
}

/* ── The display carries token boundaries, not space separators ──────────
 *
 * Field report (2026-09-06): the overlay drifted further right the further
 * along the line you looked. The display put a space between every token, so
 * the drawn string was wider than the source by one space per boundary, and
 * the width fit then shrank every glyph to compensate for width the source
 * never had.
 *
 * The separators became explicit ranges. These pin both halves: what gets
 * drawn, and that the boundaries survive their removal.
 */

TEST(CollapseTokenSeparators, DropsTheSpacesAndKeepsTheCharacters)
{
    const auto out = PopupText::collapseTokenSeparators(L"AB CD E");
    EXPECT_EQ(out.text, L"ABCDE") << "a space the source does not have must not be drawn";
    ASSERT_EQ(out.tokens.size(), 3u);
    EXPECT_EQ(out.tokens[0], std::make_pair(0, 2));
    EXPECT_EQ(out.tokens[1], std::make_pair(2, 4));
    EXPECT_EQ(out.tokens[2], std::make_pair(4, 5));
}

TEST(CollapseTokenSeparators, RangesAddressTheirOwnToken)
{
    // The property that matters downstream: every range must cut its own
    // token out of the collapsed text, or colouring and clicking land on the
    // wrong glyphs.
    const std::wstring spaced = L"日本 では オクラ";
    const auto out = PopupText::collapseTokenSeparators(spaced);
    ASSERT_EQ(out.tokens.size(), 3u);
    const auto cut = [&](std::size_t i)
    { return out.text.substr(out.tokens[i].first, out.tokens[i].second - out.tokens[i].first); };
    EXPECT_EQ(cut(0), L"日本");
    EXPECT_EQ(cut(1), L"では");
    EXPECT_EQ(cut(2), L"オクラ");
}

TEST(CollapseTokenSeparators, KeepsNewlinesBecauseVerticalTextIsLaidOutByThem)
{
    // Removing these would collapse a vertical column into a single line.
    const auto out = PopupText::collapseTokenSeparators(L"A\nB\nC");
    EXPECT_EQ(out.text, L"A\nB\nC");
    EXPECT_EQ(out.tokens.size(), 3u);
}

TEST(CollapseTokenSeparators, RunsOfSeparatorsDoNotMakeEmptyTokens)
{
    const auto out = PopupText::collapseTokenSeparators(L"  A   B  ");
    EXPECT_EQ(out.text, L"AB");
    ASSERT_EQ(out.tokens.size(), 2u);
    for (const auto &[begin, end] : out.tokens)
    {
        EXPECT_LT(begin, end) << "an empty range selects nothing and colours nothing";
    }
}

TEST(CollapseTokenSeparators, EmptyInputIsEmptyOutput)
{
    const auto out = PopupText::collapseTokenSeparators(L"");
    EXPECT_TRUE(out.text.empty());
    EXPECT_TRUE(out.tokens.empty());
}

TEST(TokenBoundsIn, FindsTheTokenUnderTheIndex)
{
    const std::vector<std::pair<int, int>> tokens{{0, 2}, {2, 4}, {4, 5}};
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 0), std::make_pair(0, 2));
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 1), std::make_pair(0, 2));
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 3), std::make_pair(2, 4));
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 4), std::make_pair(2, 4))
        << "a click at a token's end reads as that token: the caret lands there";
}

TEST(TokenBoundsIn, OutsideEveryTokenIsNoToken)
{
    const std::vector<std::pair<int, int>> tokens{{0, 2}, {4, 6}};
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 7), std::make_pair(-1, -1));
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, -1), std::make_pair(-1, -1));
    EXPECT_EQ(PopupText::tokenBoundsIn({}, 0), std::make_pair(-1, -1));
}

} // anonymous namespace
