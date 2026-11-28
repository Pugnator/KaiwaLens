/// @file tst_char_spans_corpus.cc
/// @brief Spec 067 T019 (research T-R8): where the recogniser says each
/// character of a line sits (OCRTextResult::spans), against where it truly is.
///
/// The corpus pages hold no position for each character, so the lines are
/// drawn here: every line of the OCR corpus's expected texts, set horizontally
/// in the bundled Noto Sans JP at 40 px with FreeType, the centre of each glyph's
/// ink recorded as it is drawn. The real engine reads the picture; on the lines it
/// reads exactly as drawn, a character counts when its span along the line
/// holds its true centre. The held key looks a word up from that span, so this
/// is the share of lookups that start on the right character; asserted at
/// 98 % [H].

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>

#include "ocr/paddleocr_engine.hh"
#include "ocr/raster.hh"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#ifndef PPOCR_MODEL_DIR
#define PPOCR_MODEL_DIR "models/ppocr"
#endif
#ifndef OCR_TEST_DATA_DIR
#define OCR_TEST_DATA_DIR "tests/data"
#endif
#ifndef KAIWA_FONTS_DIR
#define KAIWA_FONTS_DIR "fonts"
#endif

namespace
{
std::u32string codePoints(const std::string &utf8)
{
    std::u32string out;
    for (std::size_t i = 0; i < utf8.size();)
    {
        const auto c = static_cast<unsigned char>(utf8[i]);
        const int32_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
        char32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int32_t k = 1; k < n && i + static_cast<std::size_t>(k) < utf8.size(); ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + static_cast<std::size_t>(k)]) & 0x3F);
        }
        out.push_back(cp);
        i += static_cast<std::size_t>(n);
    }
    return out;
}

/// A line drawn black on white, BGR, and each glyph's centre along it in pixels.
struct Drawn
{
    Kaiwa::OCR::Raster::Image image;
    std::vector<float> centres;
};

Drawn draw(FT_Face face, const std::u32string &text, int32_t px)
{
    constexpr int32_t kMargin = 40;
    int32_t width = 2 * kMargin;
    for (char32_t cp : text)
    {
        if (FT_Load_Char(face, cp, FT_LOAD_DEFAULT) == 0)
        {
            width += static_cast<int32_t>(face->glyph->advance.x >> 6);
        }
    }
    const int32_t height = px * 2;
    Drawn d;
    d.image = Kaiwa::OCR::Raster::Image(width, height, 3);
    std::fill(d.image.px.begin(), d.image.px.end(), static_cast<uint8_t>(255));
    const int32_t baseline = px * 3 / 2 - px / 8;
    int32_t pen = kMargin;
    for (char32_t cp : text)
    {
        if (FT_Load_Char(face, cp, FT_LOAD_RENDER) != 0)
        {
            d.centres.push_back(static_cast<float>(pen));
            continue;
        }
        const FT_GlyphSlot g = face->glyph;
        const int32_t advance = static_cast<int32_t>(g->advance.x >> 6);
        for (uint32_t row = 0; row < g->bitmap.rows; ++row)
        {
            for (uint32_t col = 0; col < g->bitmap.width; ++col)
            {
                const int32_t x = pen + g->bitmap_left + static_cast<int32_t>(col);
                const int32_t y = baseline - g->bitmap_top + static_cast<int32_t>(row);
                if (x < 0 || y < 0 || x >= width || y >= height)
                {
                    continue;
                }
                const uint8_t ink = g->bitmap.buffer[row * static_cast<uint32_t>(g->bitmap.pitch) + col];
                uint8_t *p = d.image.px.data() + (static_cast<std::size_t>(y) * width + x) * 3;
                const auto v = static_cast<uint8_t>(255 - ink);
                p[0] = std::min(p[0], v), p[1] = std::min(p[1], v), p[2] = std::min(p[2], v);
            }
        }
        // The centre of the ink, where a learner points: not the middle of the
        // advance, which for 。 and the like lies in blank space past the dot
        // (and past the end of the line the detector boxes).
        d.centres.push_back(g->bitmap.width > 0
                                ? static_cast<float>(pen + g->bitmap_left) + static_cast<float>(g->bitmap.width) / 2.0f
                                : static_cast<float>(pen) + static_cast<float>(advance) / 2.0f);
        pen += advance;
    }
    return d;
}
} // namespace

TEST(CharSpans, OnTheCorpusLinesTheSpanHoldsTheTrueGlyphCentre)
{
    const std::string models = PPOCR_MODEL_DIR;
    const std::string font = std::string(KAIWA_FONTS_DIR) + "/NotoSansJP-Regular.ttf";
    if (!std::filesystem::exists(models + "/det.onnx") || !std::filesystem::exists(font))
    {
        GTEST_SKIP() << "no OCR models under " << models << " or no font at " << font;
    }
    Kaiwa::OCR::PaddleOCRConfig config;
    config.det_model_path = models + "/det.onnx";
    config.rec_model_path = models + "/rec.onnx";
    config.dict_path = models + "/japan_dict.txt";
    config.cpu_threads = 4;
    Kaiwa::OCR::PaddleOCREngine engine(config);
    ASSERT_TRUE(engine.init());

    FT_Library library = nullptr;
    ASSERT_EQ(FT_Init_FreeType(&library), 0);
    FT_Face face = nullptr;
    ASSERT_EQ(FT_New_Face(library, font.c_str(), 0, &face), 0);
    constexpr int32_t kPx = 40;
    FT_Set_Pixel_Sizes(face, 0, kPx);

    int32_t lines = 0, readExactly = 0;
    int64_t characters = 0, held = 0;
    for (const auto &dir : std::filesystem::directory_iterator(std::string(OCR_TEST_DATA_DIR) + "/ocr"))
    {
        std::ifstream in(dir.path() / "expected.txt");
        std::string text;
        while (std::getline(in, text))
        {
            if (!text.empty() && text.back() == '\r')
            {
                text.pop_back();
            }
            std::u32string cps = codePoints(text);
            std::erase(cps, U' ');
            if (cps.size() < 2)
            {
                continue;
            }
            ++lines;
            const Drawn d = draw(face, cps, kPx);
            const auto result = engine.recognize(d.image.view());
            if (result.items.size() != 1 || codePoints(result.items[0].text) != cps ||
                result.items[0].spans.size() != cps.size() || result.items[0].polygon.size() < 4)
            {
                continue; // read otherwise: no character to line up with
            }
            ++readExactly;
            const auto &item = result.items[0];
            float x0 = 1e9f, x1 = -1e9f;
            for (const auto &p : item.polygon)
            {
                x0 = std::min(x0, p.x);
                x1 = std::max(x1, p.x);
            }
            for (std::size_t i = 0; i < cps.size(); ++i)
            {
                const auto &span = item.spans[i];
                const float from = x0 + span.start * (x1 - x0);
                const float to = x0 + span.end * (x1 - x0);
                ++characters;
                const bool in = d.centres[i] >= from && d.centres[i] <= to;
                held += in ? 1 : 0;
                if (!in)
                {
                    std::cout << "[  INFO  ] miss: character " << i << " of " << cps.size() << " (U+" << std::hex
                              << static_cast<uint32_t>(cps[i]) << std::dec << "), centre " << d.centres[i] << ", span "
                              << from << ".." << to << ", advance "
                              << (d.centres.size() > 1 ? d.centres[1] - d.centres[0] : 0.f) << "\n";
                }
            }
        }
    }
    FT_Done_Face(face);
    FT_Done_FreeType(library);

    ASSERT_GT(readExactly, 0) << "no corpus line was read as drawn";
    const double share = static_cast<double>(held) / static_cast<double>(characters);
    std::cout << "[  INFO  ] " << lines << " line(s) drawn, " << readExactly << " read exactly; " << held << " of "
              << characters << " characters (" << share * 100.0 << " %) have the true centre inside their span\n";
    EXPECT_GE(share, 0.98);
}

#endif // KAIWA_HAS_PADDLEOCR
