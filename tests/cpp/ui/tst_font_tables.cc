/**
 * @file tst_font_tables.cc
 * @brief The font's vertical tables as JText reads them, against fontTools'
 *        reading of the same file (spec 025, research R12).
 *
 * tests/data/jtext/font-vertical-expect.txt is written by
 * tools/check_vertical_forms.py from fontTools; every line of it is checked
 * here against JText::FontTables on the bundled font. Then Unicode's vertical
 * orientation, and the two together as VerticalFont answers them.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "jtext/font_tables.hh"
#include "jtext/vertical_font.hh"
#include "jtext/vertical_orientation.hh"

#include <fstream>
#include <iterator>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

namespace
{
using JText::FontTables;
using JText::VerticalFont;
using JText::VerticalOrientation;

const std::vector<uint8_t> &fontBytes()
{
    static const std::vector<uint8_t> bytes = []
    {
        std::ifstream file(KAIWA_BUNDLED_FONT, std::ios::binary);
        return std::vector<uint8_t>(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
    }();
    return bytes;
}

const std::optional<FontTables> &tables()
{
    static const std::optional<FontTables> t = FontTables::read(fontBytes());
    return t;
}

TEST(FontTables, ReadsTheBundledFont)
{
    ASSERT_GT(fontBytes().size(), 1000u) << KAIWA_BUNDLED_FONT;
    ASSERT_TRUE(tables().has_value());
    EXPECT_TRUE(tables()->hasVerticalMetrics());
    EXPECT_FALSE(tables()->verticalSubstitutions().empty());
}

TEST(FontTables, EveryLineAgreesWithFontTools)
{
    ASSERT_TRUE(tables().has_value());
    const FontTables &t = *tables();
    std::ifstream expect(KAIWA_FONT_VERTICAL_EXPECT);
    ASSERT_TRUE(expect.good()) << KAIWA_FONT_VERTICAL_EXPECT;
    std::string line;
    int32_t cmapLines = 0;
    int32_t vertLines = 0;
    int32_t loclLines = 0;
    int32_t vmtxLines = 0;
    while (std::getline(expect, line))
    {
        std::istringstream in(line);
        std::string kind;
        in >> kind;
        if (kind == "metrics")
        {
            int32_t upm = 0, asc = 0, desc = 0, typoAsc = 0, typoDesc = 0, glyphs = 0;
            in >> upm >> asc >> desc >> typoAsc >> typoDesc >> glyphs;
            EXPECT_EQ(t.unitsPerEm(), upm);
            EXPECT_EQ(t.ascender(), asc);
            EXPECT_EQ(t.descender(), desc);
            EXPECT_EQ(t.typoAscender(), typoAsc);
            EXPECT_EQ(t.typoDescender(), typoDesc);
            EXPECT_EQ(t.glyphCount(), glyphs);
        }
        else if (kind == "cmap")
        {
            std::string hex;
            int32_t glyph = 0;
            in >> hex >> glyph;
            const uint32_t cp = static_cast<uint32_t>(std::stoul(hex, nullptr, 16));
            EXPECT_EQ(t.glyphOf(cp), glyph) << "U+" << hex;
            ++cmapLines;
        }
        else if (kind == "vert")
        {
            int32_t from = 0, to = 0;
            in >> from >> to;
            EXPECT_EQ(t.verticalOf(static_cast<uint16_t>(from)), to) << "glyph " << from;
            ++vertLines;
        }
        else if (kind == "locl")
        {
            int32_t from = 0, to = 0;
            in >> from >> to;
            EXPECT_EQ(t.localizedOf(static_cast<uint16_t>(from)), to) << "glyph " << from;
            ++loclLines;
        }
        else if (kind == "vmtx")
        {
            int32_t glyph = 0, advance = 0, tsb = 0;
            in >> glyph >> advance >> tsb;
            const auto m = t.verticalMetrics(static_cast<uint16_t>(glyph));
            EXPECT_EQ(m.advance, advance) << "glyph " << glyph;
            EXPECT_EQ(m.topBearing, tsb) << "glyph " << glyph;
            ++vmtxLines;
        }
        else if (kind == "hmtx")
        {
            int32_t glyph = 0, advance = 0;
            in >> glyph >> advance;
            EXPECT_EQ(t.horizontalAdvance(static_cast<uint16_t>(glyph)), advance) << "glyph " << glyph;
        }
    }
    EXPECT_GT(cmapLines, 50);
    EXPECT_EQ(vertLines, static_cast<int32_t>(t.verticalSubstitutions().size()))
        << "no more and no fewer than fontTools";
    EXPECT_EQ(loclLines, static_cast<int32_t>(t.localizedSubstitutions().size()));
    EXPECT_GT(loclLines, 0);
    EXPECT_GT(vmtxLines, vertLines);
}

TEST(FontTables, RefusesWhatIsNotAFont)
{
    const std::vector<uint8_t> junk(64, 0x5A);
    EXPECT_FALSE(FontTables::read(junk).has_value());
    EXPECT_FALSE(FontTables::read({}).has_value());
}

TEST(VerticalOrientation, TheReferenceCharactersHaveUnicodesClass)
{
    EXPECT_EQ(JText::verticalOrientation(0x6F22), VerticalOrientation::Upright);            // 漢
    EXPECT_EQ(JText::verticalOrientation(0x3042), VerticalOrientation::Upright);            // あ
    EXPECT_EQ(JText::verticalOrientation(0x3063), VerticalOrientation::TransformedUpright); // っ
    EXPECT_EQ(JText::verticalOrientation(0x3002), VerticalOrientation::TransformedUpright); // 。
    EXPECT_EQ(JText::verticalOrientation(0x30FC), VerticalOrientation::TransformedRotated); // ー
    EXPECT_EQ(JText::verticalOrientation(0x301C), VerticalOrientation::TransformedRotated); // 〜
    EXPECT_EQ(JText::verticalOrientation(0x300C), VerticalOrientation::TransformedRotated); // 「
    EXPECT_EQ(JText::verticalOrientation(0xFF5C), VerticalOrientation::TransformedRotated); // ｜
    EXPECT_EQ(JText::verticalOrientation(0x2013), VerticalOrientation::Rotated);            // –
    EXPECT_EQ(JText::verticalOrientation(0x2014), VerticalOrientation::Rotated);            // —
    EXPECT_EQ(JText::verticalOrientation(0x0041), VerticalOrientation::Rotated);            // A
    EXPECT_EQ(JText::verticalOrientation(0x20B9F), VerticalOrientation::Upright);           // 𠮟, beyond the BMP
    EXPECT_EQ(JText::verticalOrientation(0x10FFFF), VerticalOrientation::Rotated) << "the file's default";
}

TEST(VerticalFont, AColumnIsSetAsTheBrowserSetsIt)
{
    const auto font = VerticalFont::read(fontBytes());
    ASSERT_TRUE(font.has_value());
    const FontTables &t = font->tables();

    // ー: the font's designed vertical glyph, drawn through an alias in the
    // Private Use Area that ImGui is told about.
    const auto bar = font->glyph(0x30FC);
    EXPECT_TRUE(bar.substituted);
    EXPECT_FALSE(bar.rotate);
    EXPECT_GE(bar.draw, 0xE000u);
    EXPECT_LE(bar.draw, 0xF8FFu);
    const uint16_t barGlyph = t.verticalOf(t.glyphOf(0x30FC));
    bool aliased = false;
    for (const auto &[codepoint, glyph] : font->aliases())
    {
        aliased = aliased || (codepoint == bar.draw && glyph == barGlyph);
    }
    EXPECT_TRUE(aliased);
    EXPECT_FLOAT_EQ(bar.advance, t.verticalMetrics(barGlyph).advance / 1000.0f);
    EXPECT_FLOAT_EQ(bar.topBearing, t.verticalMetrics(barGlyph).topBearing / 1000.0f);

    // っ: its own designed glyph, placed by its own top bearing - no offset
    // constant.
    const auto small = font->glyph(0x3063);
    EXPECT_TRUE(small.substituted);
    EXPECT_GT(small.topBearing, 0.0f);

    // – : Unicode turns it and the font has no vertical glyph for it.
    const auto dash = font->glyph(0x2013);
    EXPECT_TRUE(dash.rotate);
    EXPECT_FALSE(dash.substituted);
    EXPECT_EQ(dash.draw, 0x2013u);

    // — : the Japanese form first (the full-width bar), then turned, an em
    // long - as the browser sets lang="ja" text. The font's own em dash is
    // 894 units; the bar is 1000.
    const auto emDash = font->glyph(0x2014);
    EXPECT_TRUE(emDash.substituted);
    EXPECT_TRUE(emDash.rotate);
    EXPECT_FLOAT_EQ(emDash.advance, 1.0f);

    // In a row too, the em dash is the Japanese full-width bar, written as
    // its alias; text with no Japanese form comes back as it was.
    const std::string row = font->japaneseForms("\xE5\xA4\xA7\xE2\x80\x94\xE5\xA4\xA7"); // 大—大
    EXPECT_NE(row, "\xE5\xA4\xA7\xE2\x80\x94\xE5\xA4\xA7");
    const auto rowCps = JText::codepoints(row);
    ASSERT_EQ(rowCps.size(), 3u);
    EXPECT_EQ(rowCps[0], 0x5927u);
    EXPECT_GE(rowCps[1], 0xE000u) << "an alias";
    EXPECT_EQ(rowCps[2], 0x5927u);
    EXPECT_EQ(font->japaneseForms("\xE6\xBC\xA2\xE5\xAD\x97"), "\xE6\xBC\xA2\xE5\xAD\x97"); // 漢字

    // 漢: upright, as itself, an em down the column.
    const auto kan = font->glyph(0x6F22);
    EXPECT_FALSE(kan.rotate);
    EXPECT_FALSE(kan.substituted);
    EXPECT_EQ(kan.draw, 0x6F22u);
    EXPECT_FLOAT_EQ(kan.advance, 1.0f);

    // A character the font lacks: upright, as itself, placed by the line.
    const auto missing = font->glyph(0x0E01); // Thai ko kai
    EXPECT_LT(missing.topBearing, 0.0f);

    // No alias lands on a code point the font maps, and they are sorted.
    for (std::size_t i = 0; i < font->aliases().size(); ++i)
    {
        EXPECT_EQ(t.glyphOf(font->aliases()[i].first), 0) << std::hex << font->aliases()[i].first;
        if (i > 0)
        {
            EXPECT_LT(font->aliases()[i - 1].first, font->aliases()[i].first);
        }
    }
    // ImGui's size is the hhea line; the em is 1000 of its 1448 units.
    EXPECT_NEAR(font->emOfSize(), 1000.0f / 1448.0f, 1e-6f);
    // The em box's centre (380 above the baseline) is 780 of 1448 below the top.
    EXPECT_NEAR(font->emCentreOfSize(), 780.0f / 1448.0f, 1e-6f);
}

} // namespace
