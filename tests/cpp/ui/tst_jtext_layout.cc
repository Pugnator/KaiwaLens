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

} // namespace
