/**
 * @file tst_popup_text.cc
 * @brief Unit tests for the popups' text helpers (PopupText).
 *
 * What survived spec 025 (research R11): which text is Japanese, the
 * order a reader takes the boxes in, and the UTF-8 helpers. The caret,
 * separator and GDI font-fitting helpers went with the RichEdit popups.
 */

#include <gtest/gtest.h>

#include "popup_text.hh"

#include <string>
#include <vector>

namespace
{
using namespace PopupText;

// UTF-8 literals via explicit bytes: the file is UTF-8 and GCC treats plain
// literals as such, but being explicit keeps intent readable in failures.
const std::string kMuku = "\xe5\x90\x91"; // 向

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
        {100.0f, 300.0f, 80.0f, 250.0f, true}, // left, lower
        {220.0f, 20.0f, 85.0f, 170.0f, true},  // right, upper
        {102.0f, 20.0f, 80.0f, 260.0f, true},  // left, upper
        {218.0f, 210.0f, 85.0f, 300.0f, true}, // right, lower
    };
    EXPECT_EQ(readingOrder(boxes), (std::vector<std::size_t>{1, 3, 2, 0}));
}

// Which way the text runs is the engine's word, not the boxes' shape (spec
// 025 R8): a two-glyph caption of tall boxes read as horizontal is rows,
// and short columns the engine read as vertical are columns.
TEST(PopupText, ReadingOrderFollowsTheEnginesDirectionNotTheShape)
{
    // Tall boxes, horizontal text: one row, left to right. The old ratio
    // rule read them as two columns, right to left (0, 1).
    const std::vector<TextBox> tallRows = {{200.0f, 10.0f, 30.0f, 100.0f}, {10.0f, 12.0f, 30.0f, 100.0f}};
    EXPECT_EQ(readingOrder(tallRows), (std::vector<std::size_t>{1, 0}));
    // Wide boxes the engine read as vertical: columns, the right one first.
    const std::vector<TextBox> wideColumns = {{10.0f, 10.0f, 60.0f, 40.0f, true}, {200.0f, 10.0f, 60.0f, 40.0f, true}};
    EXPECT_EQ(readingOrder(wideColumns), (std::vector<std::size_t>{1, 0}));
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
    const std::vector<TextBox> mixed = {{200.0f, 10.0f, 30.0f, 100.0f, true}, {10.0f, 10.0f, 150.0f, 30.0f}};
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

TEST(PopupText, RoundTripsUtf8AndWide)
{
    const std::string original =
        "\xe5\x90\x91\xe3\x81\x84\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99"; // 向いています
    EXPECT_EQ(wideToUtf8(utf8ToWide(original)), original);
    EXPECT_TRUE(utf8ToWide("").empty());
    EXPECT_TRUE(wideToUtf8(L"").empty());
}

// The field capture (2026-09-29): a textbook line with its furigana printed
// over 研修, which the detector read as a 100x29 box of its own above the
// 638x50 line, and recognised as けんしう. Box positions as a page lays them out.
const std::string kKenshuMisread = "\xe3\x81\x91\xe3\x82\x93\xe3\x81\x97\xe3\x81\x86"; // けんしう
const std::string kKenshuLine =
    "\xe7\xa0\x94\xe4\xbf\xae\xe3\x82\x92\xe5\x8f\x97\xe3\x81\x91\xe3\x81\xa6"; // 研修を受けて

TEST(PopupText, PrintedFuriganaOverItsKanjiIsFound)
{
    const std::vector<TextBox> boxes = {{10.0f, 2.0f, 100.0f, 29.0f}, {0.0f, 30.0f, 638.0f, 50.0f}};
    const auto furigana = printedFurigana(boxes, {kKenshuMisread, kKenshuLine});
    EXPECT_EQ(furigana, (std::vector<bool>{true, false}));
}

TEST(PopupText, AKanaLineIsNotFurigana)
{
    // As tall as the line below it: a line of its own, not a reading.
    const std::vector<TextBox> sameSize = {{10.0f, 0.0f, 100.0f, 50.0f}, {0.0f, 55.0f, 638.0f, 50.0f}};
    EXPECT_EQ(printedFurigana(sameSize, {kKenshuMisread, kKenshuLine}), (std::vector<bool>{false, false}));
    // Small, but under the line rather than over it.
    const std::vector<TextBox> below = {{10.0f, 85.0f, 100.0f, 29.0f}, {0.0f, 30.0f, 638.0f, 50.0f}};
    EXPECT_EQ(printedFurigana(below, {kKenshuMisread, kKenshuLine}), (std::vector<bool>{false, false}));
    // Small and above, but nowhere over the line.
    const std::vector<TextBox> aside = {{700.0f, 2.0f, 100.0f, 29.0f}, {0.0f, 30.0f, 638.0f, 50.0f}};
    EXPECT_EQ(printedFurigana(aside, {kKenshuMisread, kKenshuLine}), (std::vector<bool>{false, false}));
}

TEST(PopupText, OnlyKanaOverKanjiIsFurigana)
{
    const std::vector<TextBox> boxes = {{10.0f, 2.0f, 100.0f, 29.0f}, {0.0f, 30.0f, 638.0f, 50.0f}};
    // Small text with kanji in it is text, not a reading.
    EXPECT_EQ(printedFurigana(boxes, {kKenshuLine, kKenshuLine}), (std::vector<bool>{false, false}));
    // A reading over a line of kana only has no kanji to be the reading of.
    EXPECT_EQ(printedFurigana(boxes, {kKenshuMisread, kKenshuMisread}), (std::vector<bool>{false, false}));
}

TEST(PopupText, VerticalFuriganaStandsRightOfItsColumn)
{
    TextBox column{100.0f, 0.0f, 50.0f, 638.0f};
    column.vertical = true;
    TextBox ruby{152.0f, 10.0f, 29.0f, 100.0f};
    ruby.vertical = true;
    EXPECT_EQ(printedFurigana({ruby, column}, {kKenshuMisread, kKenshuLine}), (std::vector<bool>{true, false}));
    // Left of the column is where the next column is, not a reading.
    ruby.x = 60.0f;
    EXPECT_EQ(printedFurigana({ruby, column}, {kKenshuMisread, kKenshuLine}), (std::vector<bool>{false, false}));
}

TEST(PopupText, FuriganaNeedsATextPerBox)
{
    const std::vector<TextBox> boxes = {{10.0f, 2.0f, 100.0f, 29.0f}, {0.0f, 30.0f, 638.0f, 50.0f}};
    EXPECT_EQ(printedFurigana(boxes, {kKenshuMisread}), (std::vector<bool>{false, false}));
}

} // namespace
