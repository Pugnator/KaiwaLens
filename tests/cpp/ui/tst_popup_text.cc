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

TEST(PopupText, OnlyTextWithJapaneseIsJapanese)
{
    EXPECT_FALSE(hasJapanese(""));
    EXPECT_FALSE(hasJapanese("Press START to continue"));
    EXPECT_FALSE(hasJapanese("HP 120/120  Lv.5"));
    EXPECT_FALSE(hasJapanese("\xE3\x80\x82\xE3\x80\x81!?")) << "Japanese punctuation alone is not Japanese text";
    EXPECT_TRUE(hasJapanese("\xE3\x81\x82")) << "hiragana";
    EXPECT_TRUE(hasJapanese("\xE3\x82\xA2")) << "katakana";
    EXPECT_TRUE(hasJapanese("\xE9\xA3\x9F")) << "a kanji";
    EXPECT_TRUE(hasJapanese("\xEF\xBD\xB1")) << "half-width katakana";
    EXPECT_TRUE(hasJapanese("Lv.5 \xE3\x83\xAC\xE3\x83\x99\xE3\x83\xAB")) << "a box mixing both is kept whole";
    EXPECT_FALSE(hasJapanese("(ANA) (")) << "the field report";
    EXPECT_FALSE(hasJapanese("\xE3\x83\xBB")) << "the katakana middle dot alone";
    EXPECT_FALSE(hasJapanese("\xEF\xBC\xAE\xEF\xBC\xA8\xEF\xBC\xAB")) << "full-width letters";
    EXPECT_FALSE(hasJapanese("\xF0\x9F\x98\x80")) << "an emoji";
    EXPECT_TRUE(hasJapanese("\xF0\xA0\xAE\x9F")) << "a kanji beyond U+FFFF";
}

// The detector returns boxes in contour order; the reader wants reading
// order. tests/data/ocr_test_vertical.png is two columns read right to
// left, and the engine happened to return them right-first once - luck,
// not a rule. This is the rule.
TEST(PopupText, VerticalColumnsReadRightToLeftThenTopToBottom)
{
    // Left column (x 100) with two boxes, right column (x 220) with two,
    // handed over in a scrambled order.
    const std::vector<TextBox> boxes = {
        {100.0f, 300.0f, 80.0f, 250.0f}, // left, lower
        {220.0f, 20.0f, 85.0f, 170.0f},  // right, upper
        {102.0f, 20.0f, 80.0f, 260.0f},  // left, upper
        {218.0f, 210.0f, 85.0f, 300.0f}, // right, lower
    };
    EXPECT_EQ(readingOrder(boxes), (std::vector<std::size_t>{1, 3, 2, 0}));
}

TEST(PopupText, HorizontalRowsReadTopToBottomThenLeftToRight)
{
    const std::vector<TextBox> boxes = {
        {300.0f, 100.0f, 200.0f, 40.0f}, // second row, right
        {40.0f, 20.0f, 220.0f, 42.0f},   // first row, left
        {20.0f, 104.0f, 240.0f, 40.0f},  // second row, left
        {290.0f, 22.0f, 180.0f, 40.0f},  // first row, right
    };
    EXPECT_EQ(readingOrder(boxes), (std::vector<std::size_t>{1, 3, 2, 0}));
}

TEST(PopupText, ReadingOrderKeepsEveryBoxAndHandlesTheEdges)
{
    EXPECT_TRUE(readingOrder({}).empty());
    EXPECT_EQ(readingOrder({{5.0f, 5.0f, 50.0f, 20.0f}}), (std::vector<std::size_t>{0}));
    // A tie between tall and wide boxes is read as horizontal writing.
    const std::vector<TextBox> mixed = {{200.0f, 10.0f, 30.0f, 100.0f}, {10.0f, 10.0f, 150.0f, 30.0f}};
    EXPECT_EQ(readingOrder(mixed), (std::vector<std::size_t>{1, 0}));
    // The box around a quad's corners, whatever order they come in.
    const TextBox b = boxAround({{50.0f, 10.0f}, {10.0f, 10.0f}, {10.0f, 90.0f}, {50.0f, 90.0f}});
    EXPECT_FLOAT_EQ(b.x, 10.0f);
    EXPECT_FLOAT_EQ(b.y, 10.0f);
    EXPECT_FLOAT_EQ(b.w, 40.0f);
    EXPECT_FLOAT_EQ(b.h, 80.0f);
}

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

TEST(PopupText, VerticalTokensKeepTheirWords)
{
    // ワールド ワイド tokenized flat, then laid out one glyph per line: the
    // ranges follow the glyphs, so a click on any of ワールド's four lines is
    // a click on ワールド. It was ワ alone (field report, 2026-09-25).
    const auto column = verticalizeTokens(collapseTokenSeparators(L"ワールド ワイド"));
    EXPECT_EQ(column.text, L"ワ\nー\nル\nド\nワ\nイ\nド");
    ASSERT_EQ(column.tokens.size(), 2u);
    EXPECT_EQ(column.tokens[0], std::make_pair(0, 7));
    EXPECT_EQ(column.tokens[1], std::make_pair(8, 13));
    EXPECT_EQ(tokenBoundsIn(column.tokens, 4), std::make_pair(0, 7));
    EXPECT_EQ(stripSeparators(column.text, 0, 7), L"ワールド");
    EXPECT_EQ(tokenBoundsIn(column.tokens, 10), std::make_pair(8, 13));
    // The newline between the words belongs to neither.
    EXPECT_EQ(tokenBoundsIn(column.tokens, 7), std::make_pair(0, 7));
}

TEST(PopupText, VerticalTokensKeepSurrogatePairsOnOneLine)
{
    // 𠮷 is two UTF-16 units and one glyph: one line, not two.
    const auto column = verticalizeTokens(collapseTokenSeparators(L"𠮷野 家"));
    EXPECT_EQ(column.text, L"𠮷\n野\n家");
    ASSERT_EQ(column.tokens.size(), 2u);
    EXPECT_EQ(column.tokens[0], std::make_pair(0, 4));
    EXPECT_EQ(column.tokens[1], std::make_pair(5, 6));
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
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 4), std::make_pair(4, 5))
        << "touching tokens: an index is the token that starts there, not the one that ends there";
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 5), std::make_pair(4, 5)) << "the end of the text: the last token";
}

TEST(TokenBoundsIn, ACaretIsTurnedIntoTheGlyphUnderThePoint)
{
    // Glyphs 20 px wide from x 1: glyph 0 is 1..21, glyph 1 is 21..41.
    EXPECT_EQ(PopupText::glyphIndexFromCaret(1, 17, 21), 0) << "right part of glyph 0: caret 1, glyph 0";
    EXPECT_EQ(PopupText::glyphIndexFromCaret(1, 25, 21), 1) << "left part of glyph 1";
    EXPECT_EQ(PopupText::glyphIndexFromCaret(0, 3, 1), 0);
    EXPECT_EQ(PopupText::glyphIndexFromCaret(0, 0, 1), 0) << "nothing left of the first glyph";
}

TEST(TokenBoundsIn, OutsideEveryTokenIsNoToken)
{
    const std::vector<std::pair<int, int>> tokens{{0, 2}, {4, 6}};
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, 7), std::make_pair(-1, -1));
    EXPECT_EQ(PopupText::tokenBoundsIn(tokens, -1), std::make_pair(-1, -1));
    EXPECT_EQ(PopupText::tokenBoundsIn({}, 0), std::make_pair(-1, -1));
}

} // anonymous namespace

// ── fitFontWidth ────────────────────────────────────────────────────────
//
// Sizing by height alone leaves the drawn string narrower than the box
// whenever it has fewer or narrower glyphs than the line underneath, and the
// text is then left-aligned - so the first glyph lands right and every glyph
// after it drifts, the error growing left to right. That is what a screenshot
// showed as "the characters are offset" (field report, 2026-09-10).

namespace
{
/// A font whose rendered width scales linearly with the average character
/// width, which is what lfWidth does: `chars` glyphs at `avg` pixels each.
/// avg 0 means the font's own aspect, here `naturalAvg`.
PopupText::MeasureAtWidth linearWidth(int chars, int naturalAvg)
{
    return [chars, naturalAvg](int avg) { return (avg == 0 ? naturalAvg : avg) * chars; };
}
} // namespace

TEST(FitFontWidth, StretchesNarrowTextToSpanTheBox)
{
    // 10 glyphs at 20px = 200 natural, in a 300px box. Left-aligned that
    // leaves 100px of drift by the right-hand end; stretched, the string ends
    // where the box does.
    const int avg = PopupText::fitFontWidth(300, 200, 20, linearWidth(10, 20));
    ASSERT_GT(avg, 0) << "a stretchable string should not keep its natural aspect";
    EXPECT_EQ(avg * 10, 300) << "the drawn string should span the box";
    EXPECT_GT(avg, 20) << "stretched, not condensed";
}

TEST(FitFontWidth, CondensesWideTextToSpanTheBox)
{
    // The other direction: 10 glyphs at 20px in a 150px box.
    const int avg = PopupText::fitFontWidth(150, 200, 20, linearWidth(10, 20));
    ASSERT_GT(avg, 0);
    EXPECT_LE(avg * 10, 150) << "must never overflow the box";
    EXPECT_LT(avg, 20) << "condensed, not stretched";
}

TEST(FitFontWidth, NeverOverflowsTheBox)
{
    // The property that matters most: whatever it returns, the text still fits.
    for (int boxW = 40; boxW <= 400; boxW += 7)
    {
        const int avg = PopupText::fitFontWidth(boxW, 200, 20, linearWidth(10, 20));
        const int drawn = (avg == 0 ? 20 : avg) * 10;
        if (avg != 0)
        {
            EXPECT_LE(drawn, boxW) << "boxW " << boxW << " overflowed at avg " << avg;
        }
    }
}

TEST(FitFontWidth, LeavesAlreadyCorrectTextAlone)
{
    // Distorting a font to chase a pixel or two of rounding is worse than
    // leaving it be, so a near-exact natural fit keeps its own aspect.
    EXPECT_EQ(PopupText::fitFontWidth(200, 200, 20, linearWidth(10, 20)), 0);
    EXPECT_EQ(PopupText::fitFontWidth(201, 200, 20, linearWidth(10, 20)), 0);
    EXPECT_EQ(PopupText::fitFontWidth(199, 200, 20, linearWidth(10, 20)), 0);
}

TEST(FitFontWidth, RefusesToDistortBeyondLegibility)
{
    // A box a fifth of the natural width would need glyphs nobody can read.
    // The bound holds and the caller shrinks the text instead - an overlay
    // that lines up perfectly and cannot be read has aligned nothing.
    EXPECT_EQ(PopupText::fitFontWidth(40, 200, 20, linearWidth(10, 20)), 0)
        << "condensing past the floor should decline, not return unreadable glyphs";

    // And the stretch direction is bounded too.
    const int avg = PopupText::fitFontWidth(2000, 200, 20, linearWidth(10, 20));
    EXPECT_LE(avg, static_cast<int>(20 * 1.8f + 1)) << "stretched past the ceiling";
}

TEST(FitFontWidth, DegenerateInputsKeepTheNaturalAspect)
{
    // Nothing measurable: say so by returning 0 rather than inventing a width.
    EXPECT_EQ(PopupText::fitFontWidth(0, 200, 20, linearWidth(10, 20)), 0);
    EXPECT_EQ(PopupText::fitFontWidth(300, 0, 20, linearWidth(10, 20)), 0);
    EXPECT_EQ(PopupText::fitFontWidth(300, 200, 0, linearWidth(10, 20)), 0);
    EXPECT_EQ(PopupText::fitFontWidth(300, 200, 20, nullptr), 0);
}

TEST(FitFontWidth, TheDriftItRemovesIsTheOneThatWasReported)
{
    // Stated as the symptom rather than the mechanism. Ten glyphs covering a
    // line 1.4x wider than they naturally draw: left-aligned, the last glyph
    // starts 80px away from the character it is supposed to sit on.
    constexpr int kChars = 10;
    constexpr int kNaturalAvg = 20;
    constexpr int kBox = 280;

    const int leftAlignedDrift = kBox - kNaturalAvg * kChars;
    ASSERT_EQ(leftAlignedDrift, 80) << "fixture no longer describes the reported case";

    const int avg = PopupText::fitFontWidth(kBox, kNaturalAvg * kChars, kNaturalAvg, linearWidth(kChars, kNaturalAvg));
    ASSERT_GT(avg, 0);
    const int stretchedDrift = kBox - avg * kChars;
    EXPECT_LE(stretchedDrift, 9) << "still " << stretchedDrift << "px short of the box's right edge";
}

// ── Small text ──────────────────────────────────────────────────────────
//
// Field report, 2026-09-10: "small fonts are kind of misscaled", with a
// screenshot of furigana-sized boxes whose glyphs had collapsed into each
// other while the headline-sized boxes were merely a little wide.
//
// Two causes, and the size dependence is the fingerprint of the first.

TEST(FitFontWidth, LargeTextCondensesAndSmallTextDeclines)
{
    // 30 glyphs of 40px in a 1000px box: 33px each, comfortably above both
    // floors, so it condenses and the line spans its box.
    const int headline = PopupText::fitFontWidth(1000, 1200, 40, linearWidth(30, 40));
    EXPECT_GT(headline, 0) << "large text has room to be condensed";
    EXPECT_GE(headline, 6) << "and lands well above the pixel floor";
    EXPECT_LE(headline * 30, 1000);

    // 10 glyphs of 11px asked into a 50px box: 5px each, under the floor.
    // Declines, and the caller shrinks the text bodily instead.
    EXPECT_EQ(PopupText::fitFontWidth(50, 110, 11, linearWidth(10, 11)), 0)
        << "5px glyphs are the mush the report was about";

    // The boundary is where it says it is: one pixel more of box is enough.
    EXPECT_EQ(PopupText::fitFontWidth(60, 110, 11, linearWidth(10, 11)), 6) << "exactly at the floor is still allowed";
}

TEST(FitFontWidth, TheFloorIsPixelsNotRatio)
{
    // Explicit: hold the ratio constant and vary only the size. The large case
    // condenses, the small one refuses, and only an absolute floor can tell
    // them apart.
    constexpr int kChars = 10;
    const int big = PopupText::fitFontWidth(300, 400, 40, linearWidth(kChars, 40));
    const int small = PopupText::fitFontWidth(30, 40, 4, linearWidth(kChars, 4));
    EXPECT_GT(big, 0) << "0.75x of 40px is 30px - fine";
    EXPECT_EQ(small, 0) << "0.75x of 4px is 3px - not fine, and the ratio is identical";
}

TEST(FitFontWidth, SmallTextThatNeedsStretchingIsStillStretched)
{
    // The floor is a floor, not a ban on touching small text. A short string
    // in a wide box is the drift case, and it applies at every size.
    const int avg = PopupText::fitFontWidth(120, 80, 8, linearWidth(10, 8));
    ASSERT_GT(avg, 0) << "stretching small text is safe - it makes glyphs bigger";
    EXPECT_GT(avg, 8);
    EXPECT_LE(avg * 10, 120);
}

TEST(FitFontWidth, DecliningLeavesTheCallerToShrinkInstead)
{
    // What "return 0" means downstream: keep the natural aspect, and let
    // fitFontHeight do the work. Both halves have to agree that 0 is the
    // no-distortion answer, since the caller passes it straight to CreateFont
    // where 0 means "the font's own aspect".
    EXPECT_EQ(PopupText::fitFontWidth(20, 200, 20, linearWidth(10, 20)), 0);
}
