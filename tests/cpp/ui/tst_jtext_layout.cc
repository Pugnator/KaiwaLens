/**
 * @file tst_jtext_layout.cc
 * @brief The Japanese text widget's layout, without a font (spec 025, T006).
 *
 * The measure charges ten pixels per codepoint at full size, scaled, so every
 * expected number can be worked out by hand. What is pinned: words wrap
 * between words and break inside one only when it alone is too long; ruby
 * sits over its base and a wide reading spaces the base out; fitting a box
 * settles on the largest size that fits; the same request gives the same
 * layout twice.
 */

#include <gtest/gtest.h>

#include "jtext/jtext_layout.hpp"

#include <string>
#include <vector>

namespace
{
using JText::Direction;
using JText::Layout;
using JText::Measure;
using JText::Request;
using JText::Token;

constexpr float kChar = 10.0f;

Measure tenPerCodepoint()
{
    Measure m;
    m.width = [](std::string_view text, float size)
    { return static_cast<float>(JText::codepoints(text).size()) * kChar * (size / 10.0f); };
    m.lineHeight = 1.0f;
    return m;
}

Token word(const std::string &text, bool actionable = true)
{
    Token t;
    t.text = text;
    t.actionable = actionable;
    return t;
}

Request request(std::vector<Token> tokens, float wrap = 0.0f)
{
    Request r;
    r.tokens = std::move(tokens);
    r.fontSize = 10.0f; // one codepoint = 10 px
    r.wrap = wrap;
    r.lineGap = 0.0f;
    return r;
}

TEST(JTextLayout, WordsInReadingOrderWithOneRectEach)
{
    const Layout l = JText::layout(request({word("私"), word("は"), word("学生"), word("です"), word("。", false)}),
                                   tenPerCodepoint());
    ASSERT_EQ(l.words.size(), 5u);
    ASSERT_EQ(l.cells.size(), 7u);
    EXPECT_EQ(l.lines, 1);
    EXPECT_FLOAT_EQ(l.words[2].min.x, 20.0f);
    EXPECT_FLOAT_EQ(l.words[2].max.x, 40.0f);
    EXPECT_EQ(l.words[2].token, 2);
    EXPECT_FLOAT_EQ(l.size.x, 70.0f);
    EXPECT_FLOAT_EQ(l.size.y, 10.0f);
    // Every glyph once, in order, with its bytes.
    EXPECT_EQ(l.cells[2].token, 2);
    EXPECT_EQ(l.cells[2].byteBegin, 0);
    EXPECT_EQ(l.cells[3].byteBegin, 3);
    EXPECT_EQ(l.cells[3].byteEnd, 6);
    EXPECT_EQ(l.direction, Direction::Horizontal);
    for (const auto &cell : l.cells)
    {
        EXPECT_FALSE(cell.rotate);
        EXPECT_EQ(cell.form, JText::VerticalForm::None);
    }
}

TEST(JTextLayout, WrapsBetweenWordsNeverInsideOne)
{
    // 私 は 学生 です = 1+1+2+2 codepoints; a 45 px line takes 私は学生 (40)
    // and です goes down whole.
    const Layout l =
        JText::layout(request({word("私"), word("は"), word("学生"), word("です")}, 45.0f), tenPerCodepoint());
    ASSERT_EQ(l.words.size(), 4u);
    EXPECT_EQ(l.lines, 2);
    EXPECT_EQ(l.words[3].line, 1);
    EXPECT_FLOAT_EQ(l.words[3].min.x, 0.0f);
    EXPECT_FLOAT_EQ(l.words[3].max.x, 20.0f);
    EXPECT_FLOAT_EQ(l.words[3].min.y, 10.0f);
    EXPECT_FLOAT_EQ(l.size.x, 40.0f);
    EXPECT_FLOAT_EQ(l.size.y, 20.0f);
}

TEST(JTextLayout, AWordLongerThanTheLineBreaksAtAGlyphAndKeepsItsIndex)
{
    const Layout l = JText::layout(request({word("は"), word("ウェッブサイト")}, 40.0f), tenPerCodepoint());
    // は fills 10; the seven-glyph word cannot fit on any line, so it breaks:
    // three glyphs after は (to 40), then four on the next line.
    ASSERT_EQ(l.words.size(), 3u);
    EXPECT_EQ(l.words[1].token, 1);
    EXPECT_EQ(l.words[2].token, 1);
    EXPECT_EQ(l.words[1].line, 0);
    EXPECT_EQ(l.words[2].line, 1);
    EXPECT_FLOAT_EQ(l.words[1].min.x, 10.0f);
    EXPECT_FLOAT_EQ(l.words[1].max.x, 40.0f);
    EXPECT_FLOAT_EQ(l.words[2].min.x, 0.0f);
    EXPECT_FLOAT_EQ(l.words[2].max.x, 40.0f);
    int glyphsOfWord = 0;
    for (const auto &cell : l.cells)
    {
        glyphsOfWord += cell.token == 1 ? 1 : 0;
    }
    EXPECT_EQ(glyphsOfWord, 7);
}

TEST(JTextLayout, RubySitsOverItsBaseAndAWideReadingSpacesTheBase)
{
    Token taberu = word("食べる");
    taberu.ruby = "たべる";
    Token otona = word("大人");
    otona.ruby = "おとな"; // three kana over two kanji: the base is spaced out
    Request r = request({taberu, otona});
    r.rubyScale = 0.5f;
    const Layout l = JText::layout(r, tenPerCodepoint());
    ASSERT_EQ(l.ruby.size(), 2u);
    // A ruby band above every row: cells sit 5 px (half a line) below the top.
    EXPECT_FLOAT_EQ(l.cells.front().pos.y, 5.0f);
    EXPECT_FLOAT_EQ(l.size.y, 15.0f);
    // 食[た]べる: 食 is 10 wide, た at half size is 5: the column is 10, ruby centred at 2.5.
    EXPECT_FLOAT_EQ(l.ruby[0].positions[0].x, 2.5f);
    EXPECT_FLOAT_EQ(l.ruby[0].positions[0].y, 0.0f);
    // 大人 (20) under おとな (15): no spacing needed, the word is 20 wide and starts at 30.
    EXPECT_FLOAT_EQ(l.words[1].min.x, 30.0f);
    EXPECT_FLOAT_EQ(l.words[1].max.x, 50.0f);
    EXPECT_FLOAT_EQ(l.ruby[1].positions[0].x, 32.5f);
}

TEST(JTextLayout, FitPicksTheLargestSizeThatFits)
{
    Request r;
    r.tokens = {word("認めました")}; // five codepoints: 5 * size wide, size tall
    r.fit = {60.0f, 30.0f};
    r.lineGap = 0.0f;
    const Layout l = JText::layout(r, tenPerCodepoint());
    // Height allows 30; width allows 12 per glyph; the largest half-step is 12.
    EXPECT_FLOAT_EQ(l.fontSize, 12.0f);
    EXPECT_FLOAT_EQ(l.size.x, 60.0f);
    EXPECT_LE(l.size.y, 30.0f);
}

TEST(JTextLayout, DeterministicOnRepeat)
{
    const Request r = request({word("私"), word("は"), word("学生"), word("です")}, 35.0f);
    const Layout a = JText::layout(r, tenPerCodepoint());
    const Layout b = JText::layout(r, tenPerCodepoint());
    ASSERT_EQ(a.cells.size(), b.cells.size());
    for (std::size_t i = 0; i < a.cells.size(); ++i)
    {
        EXPECT_FLOAT_EQ(a.cells[i].pos.x, b.cells[i].pos.x);
        EXPECT_FLOAT_EQ(a.cells[i].pos.y, b.cells[i].pos.y);
    }
}

TEST(JTextLayout, EmptyAndUnmeasurableGiveNothing)
{
    EXPECT_TRUE(JText::layout(request({}), tenPerCodepoint()).cells.empty());
    EXPECT_TRUE(JText::layout(request({word("私")}), Measure{}).cells.empty());
}

// ── Vertical (T029): columns top to bottom, right to left ────────────────

Request vertical(std::vector<Token> tokens, float wrap = 0.0f)
{
    Request r = request(std::move(tokens), wrap);
    r.direction = Direction::Vertical;
    return r;
}

TEST(JTextLayout, VerticalColumnsRunRightToLeftAndGlyphsTopToBottom)
{
    // 私 は 学生 です with a 45 px column: 私は学生 (40) in the first column,
    // です in the second - which stands to the LEFT of it.
    const Layout l =
        JText::layout(vertical({word("私"), word("は"), word("学生"), word("です")}, 45.0f), tenPerCodepoint());
    EXPECT_EQ(l.direction, Direction::Vertical);
    ASSERT_EQ(l.cells.size(), 6u);
    ASSERT_EQ(l.words.size(), 4u);
    EXPECT_EQ(l.lines, 2);
    // The first column is the rightmost (x 10), top to bottom.
    EXPECT_FLOAT_EQ(l.cells[0].pos.x, 10.0f);
    EXPECT_FLOAT_EQ(l.cells[0].pos.y, 0.0f);
    EXPECT_FLOAT_EQ(l.cells[1].pos.y, 10.0f);
    EXPECT_FLOAT_EQ(l.cells[3].pos.y, 30.0f);
    EXPECT_EQ(l.cells[3].line, 0);
    // です broke to the next column, on the left, from the top.
    EXPECT_EQ(l.words[3].line, 1);
    EXPECT_FLOAT_EQ(l.words[3].min.x, 0.0f);
    EXPECT_FLOAT_EQ(l.words[3].max.x, 10.0f);
    EXPECT_FLOAT_EQ(l.words[3].min.y, 0.0f);
    EXPECT_FLOAT_EQ(l.words[3].max.y, 20.0f);
    EXPECT_FLOAT_EQ(l.cells[4].pos.x, 0.0f);
    EXPECT_FLOAT_EQ(l.size.x, 20.0f);
    EXPECT_FLOAT_EQ(l.size.y, 40.0f);
}

TEST(JTextLayout, VerticalWordLongerThanTheColumnBreaksAtAGlyphAndKeepsItsIndex)
{
    // は and a seven-glyph word in a 40 px column: three of its glyphs after
    // は, four at the top of the next column.
    const Layout l = JText::layout(vertical({word("は"), word("ワールドワイド")}, 40.0f), tenPerCodepoint());
    ASSERT_EQ(l.words.size(), 3u);
    EXPECT_EQ(l.words[1].token, 1);
    EXPECT_EQ(l.words[2].token, 1);
    EXPECT_EQ(l.words[1].line, 0);
    EXPECT_EQ(l.words[2].line, 1);
    EXPECT_FLOAT_EQ(l.words[1].min.y, 10.0f);
    EXPECT_FLOAT_EQ(l.words[1].max.y, 40.0f);
    EXPECT_FLOAT_EQ(l.words[1].min.x, 10.0f) << "the first column is on the right";
    EXPECT_FLOAT_EQ(l.words[2].min.y, 0.0f);
    EXPECT_FLOAT_EQ(l.words[2].max.y, 40.0f);
    EXPECT_FLOAT_EQ(l.words[2].min.x, 0.0f);
    int glyphsOfWord = 0;
    for (const auto &cell : l.cells)
    {
        glyphsOfWord += cell.token == 1 ? 1 : 0;
    }
    EXPECT_EQ(glyphsOfWord, 7);
}

TEST(JTextLayout, VerticalCellsTakeTheirFormFromTheTable)
{
    // 「 ー っ 漢: a bracket with a vertical form, the long-vowel mark with
    // none, a small kana, a plain kanji.
    const std::vector<Token> tokens = {word("「", false), word("ーっ漢")};
    const Layout l = JText::layout(vertical(tokens), tenPerCodepoint());
    ASSERT_EQ(l.cells.size(), 4u);

    EXPECT_EQ(l.cells[0].form, JText::VerticalForm::Substitute);
    EXPECT_EQ(l.cells[0].codepoint, 0xFE41u) << "PRESENTATION FORM FOR VERTICAL LEFT CORNER BRACKET";
    EXPECT_FALSE(l.cells[0].rotate);

    EXPECT_EQ(l.cells[1].form, JText::VerticalForm::Rotate);
    EXPECT_EQ(l.cells[1].codepoint, 0x30FCu) << "drawn as itself, turned";
    EXPECT_TRUE(l.cells[1].rotate);

    // っ at y 20 in a 10 px column: 0.1 em right and up, 1 px each way.
    EXPECT_EQ(l.cells[2].form, JText::VerticalForm::Offset);
    EXPECT_FLOAT_EQ(l.cells[2].pos.x, 1.0f);
    EXPECT_FLOAT_EQ(l.cells[2].pos.y, 19.0f);
    EXPECT_FALSE(l.cells[2].rotate);

    EXPECT_EQ(l.cells[3].form, JText::VerticalForm::None);
    EXPECT_FLOAT_EQ(l.cells[3].pos.x, 0.0f);
    EXPECT_FLOAT_EQ(l.cells[3].pos.y, 30.0f);

    // The same words laid out horizontally carry no form at all.
    const Layout flat = JText::layout(request(tokens), tenPerCodepoint());
    ASSERT_EQ(flat.cells.size(), 4u);
    for (const auto &cell : flat.cells)
    {
        EXPECT_EQ(cell.form, JText::VerticalForm::None);
        EXPECT_FALSE(cell.rotate);
    }
    EXPECT_EQ(flat.cells[0].codepoint, 0x300Cu) << "the horizontal bracket, not the vertical one";
}

TEST(JTextLayout, VerticalSubstitutesAreMeasuredAsTheFormThatIsDrawn)
{
    // The en dash's own advance is about half an em; its vertical form's is
    // a full em. Measured as the source, its cell was short and the glyph
    // after it rode up into it (the dashes set, T031).
    Measure m = tenPerCodepoint();
    m.width = [](std::string_view text, float size)
    {
        const auto cps = JText::codepoints(text);
        float w = 0.0f;
        for (const uint32_t cp : cps)
        {
            w += (cp == 0x2013 ? 5.0f : 10.0f) * (size / 10.0f);
        }
        return w;
    };
    const Layout l = JText::layout(vertical({word("–", false), word("漢")}), m);
    ASSERT_EQ(l.cells.size(), 2u);
    EXPECT_EQ(l.cells[0].codepoint, 0xFE32u);
    EXPECT_FLOAT_EQ(l.cells[0].size.y, 10.0f) << "a full em, the form's advance";
    EXPECT_FLOAT_EQ(l.cells[1].pos.y, 10.0f) << "the next glyph starts a cell below";
    // Laid out horizontally the dash is itself, half an em.
    const Layout flat = JText::layout(request({word("–", false), word("漢")}), m);
    EXPECT_FLOAT_EQ(flat.cells[1].pos.x, 5.0f);
}

TEST(JTextLayout, VerticalRubyStandsToTheRightOfItsColumn)
{
    Token taberu = word("食べる");
    taberu.ruby = "たべる";
    Request r = vertical({taberu});
    r.rubyScale = 0.5f;
    const Layout l = JText::layout(r, tenPerCodepoint());
    ASSERT_EQ(l.ruby.size(), 1u);
    ASSERT_FALSE(l.ruby[0].positions.empty());
    // One column, 10 wide, with a 5 px ruby band on its right.
    EXPECT_FLOAT_EQ(l.cells.front().pos.x, 0.0f);
    EXPECT_FLOAT_EQ(l.ruby[0].positions[0].x, 10.0f);
    // た (5 tall at half size) centred beside 食 (10): 2.5 down.
    EXPECT_FLOAT_EQ(l.ruby[0].positions[0].y, 2.5f);
    EXPECT_FLOAT_EQ(l.words[0].max.x, 15.0f) << "the word's rect takes its ruby in";
    EXPECT_FLOAT_EQ(l.size.x, 15.0f);
}

TEST(JTextLayout, VerticalFitIsBoundByTheBoxsWidth)
{
    // 認め ました in a 30 x 40 box. Every size above 13 would break a word
    // (ました is 3 glyphs: 13.5 * 3 > 40); at 13 認め fills 26 of the first
    // column and ました (39) the second, 26 px wide in all.
    Request r;
    r.tokens = {word("認め"), word("ました")};
    r.direction = Direction::Vertical;
    r.fit = {30.0f, 40.0f};
    r.lineGap = 0.0f;
    const Layout l = JText::layout(r, tenPerCodepoint());
    EXPECT_FLOAT_EQ(l.fontSize, 13.0f);
    EXPECT_EQ(l.lines, 2);
    EXPECT_LE(l.size.x, 30.0f);
    EXPECT_LE(l.size.y, 40.0f);
    ASSERT_EQ(l.words.size(), 2u) << "no word broken";

    // A narrow box: the column's width is the limit.
    r.fit = {12.0f, 100.0f};
    const Layout narrow = JText::layout(r, tenPerCodepoint());
    EXPECT_FLOAT_EQ(narrow.fontSize, 12.0f);
    EXPECT_EQ(narrow.lines, 1);
}

} // namespace
