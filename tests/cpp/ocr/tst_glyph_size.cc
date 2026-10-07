/**
 * @file tst_glyph_size.cc
 * @brief How tall a recognised line's glyphs are, measured in the image
 *        (spec 036 US2): synthetic lines whose ink height is known.
 */
#include <cstdint>
#include <gtest/gtest.h>

#include "ocr/postprocess.hh"
#include "ocr/raster.hh"

#include <algorithm>

using Kaiwa::OCR::measureGlyphSize;
using Kaiwa::OCR::Raster::Image;

namespace
{
/// Paint the rectangle [@p x0, @p x1] x [@p y0, @p y1], inclusive, grey @p v.
void fill(Image &img, int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint8_t v)
{
    for (int32_t y = y0; y <= y1; ++y)
    {
        std::fill(img.row(y) + static_cast<std::size_t>(x0) * 3, img.row(y) + static_cast<std::size_t>(x1 + 1) * 3, v);
    }
}

/// A crop @p rows tall of light ground with dark "glyphs" (blocks with gaps
/// between them, as characters are) spanning rows [@p top, @p top + @p ink).
Image line(int32_t rows, int32_t top, int32_t ink, bool lightOnDark = false)
{
    const uint8_t ground = lightOnDark ? 30 : 235;
    const uint8_t glyph = lightOnDark ? 240 : 20;
    Image img(240, rows, 3);
    std::fill(img.px.begin(), img.px.end(), ground);
    for (int32_t x = 10; x + 20 < img.width; x += 28)
    {
        fill(img, x, top, x + 19, top + ink - 1, glyph);
    }
    return img;
}
} // namespace

TEST(GlyphSize, DarkTextOnLight)
{
    EXPECT_NEAR(measureGlyphSize(line(60, 20, 20).view()), 20.f, 1.f);
}

TEST(GlyphSize, LightTextOnDark)
{
    EXPECT_NEAR(measureGlyphSize(line(60, 18, 24, true).view()), 24.f, 1.f);
}

TEST(GlyphSize, SpecksDoNotWidenIt)
{
    Image img = line(60, 20, 20);
    // Two single-pixel specks well above and below the line.
    fill(img, 50, 3, 50, 3, 0);
    fill(img, 120, 55, 120, 55, 0);
    EXPECT_NEAR(measureGlyphSize(img.view()), 20.f, 1.f);
}

TEST(GlyphSize, ASliverAtTheEdgeIsNotTheLine)
{
    // The bottom of the line above, cut by the crop, at its top edge.
    Image img = line(70, 30, 26);
    fill(img, 0, 0, img.width - 1, 3, 20);
    EXPECT_NEAR(measureGlyphSize(img.view()), 26.f, 1.f);
}

TEST(GlyphSize, NothingToMeasure)
{
    EXPECT_EQ(measureGlyphSize(Image().view()), 0.f);
    Image flat(50, 2, 3);
    std::fill(flat.px.begin(), flat.px.end(), uint8_t{200});
    EXPECT_EQ(measureGlyphSize(flat.view()), 0.f);
}
