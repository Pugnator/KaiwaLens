/// @file tst_lens_placement.cc
/// @brief Spec 068 T023 (research T-R6, SC-003): where Lens Mode puts its
/// marks, against where the glyphs truly are, at 100 % and 150 %.
///
/// The corpus lines are drawn with FreeType in the bundled Noto Sans JP at
/// 40 px (100 %) and 60 px (150 %), each glyph's ink box kept as it is drawn;
/// the real engine reads them, SessionCore::linesFrom makes the cache's line,
/// and the real layout (layoutLens) places the marks. Each run of kanji gets a
/// reading (the annotator needs the dictionaries; where a reading goes depends
/// on the run, not on what it says). Measured: each reading's centre against
/// its run's ink centre, within a quarter of the glyph size [H]; no reading
/// and no underline over the ink of the line.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>

#include "ocr/paddleocr_engine.hh"
#include "ocr/raster.hh"
#include "screen_text/lens_layout.hh"
#include "screen_text/session_core.hh"

#include <ft2build.h>
#include FT_FREETYPE_H

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <unordered_map>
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

using namespace Kaiwa::ScreenText;

namespace
{
std::u32string codePointsOf(const std::string &utf8)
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

bool isKanji(char32_t c)
{
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || c == 0x3005;
}

struct Ink
{
    float left = 0, right = 0, top = 0, bottom = 0; ///< in the drawn picture
    bool any = false;
};

struct Drawn
{
    Kaiwa::OCR::Raster::Image image;
    std::vector<Ink> glyphs;
};

Drawn draw(FT_Face face, const std::u32string &text, int32_t px)
{
    const int32_t margin = px;
    int32_t width = 2 * margin;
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
    int32_t pen = margin;
    for (char32_t cp : text)
    {
        Ink ink;
        if (FT_Load_Char(face, cp, FT_LOAD_RENDER) == 0)
        {
            const FT_GlyphSlot g = face->glyph;
            if (g->bitmap.width > 0 && g->bitmap.rows > 0)
            {
                ink = {static_cast<float>(pen + g->bitmap_left),
                       static_cast<float>(pen + g->bitmap_left + static_cast<int32_t>(g->bitmap.width)),
                       static_cast<float>(baseline - g->bitmap_top),
                       static_cast<float>(baseline - g->bitmap_top + static_cast<int32_t>(g->bitmap.rows)), true};
            }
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
                    const uint8_t v = static_cast<uint8_t>(
                        255 - g->bitmap.buffer[row * static_cast<uint32_t>(g->bitmap.pitch) + col]);
                    uint8_t *p = d.image.px.data() + (static_cast<std::size_t>(y) * width + x) * 3;
                    p[0] = std::min(p[0], v), p[1] = std::min(p[1], v), p[2] = std::min(p[2], v);
                }
            }
            pen += static_cast<int32_t>(g->advance.x >> 6);
        }
        d.glyphs.push_back(ink);
    }
    return d;
}
} // namespace

TEST(LensPlacement, OnDrawnCorpusLinesReadingsSitOverTheirKanjiAndNoMarkCoversTheInk)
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

    std::vector<std::u32string> texts;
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
            std::u32string cps = codePointsOf(text);
            std::erase(cps, U' ');
            if (std::any_of(cps.begin(), cps.end(), isKanji))
            {
                texts.push_back(cps);
            }
        }
    }
    ASSERT_FALSE(texts.empty());

    constexpr int32_t kOriginX = 100, kOriginY = 300; // room above the line for its readings
    const Rect monitor{0, 0, 6000, 2000};
    for (const auto &[px, scale] : {std::pair{40, "100 %"}, std::pair{60, "150 %"}})
    {
        FT_Set_Pixel_Sizes(face, 0, static_cast<FT_UInt>(px));
        int32_t lines = 0, readings = 0, centred = 0, readingOverInk = 0, underlines = 0, underlineOverInk = 0;
        float worst = 0.0f;
        for (const std::u32string &cps : texts)
        {
            const Drawn d = draw(face, cps, px);
            const auto result = engine.recognize(d.image.view());
            if (result.items.size() != 1 || codePointsOf(result.items[0].text) != cps)
            {
                continue; // read otherwise: nothing to line up with
            }
            auto cache = SessionCore::linesFrom(result.items, kOriginX, kOriginY, 1.0, SessionCore::Clock::now());
            if (cache.size() != 1)
            {
                continue;
            }
            ++lines;
            CacheLine &line = cache[0];
            line.id = 1;
            line.state = LineState::Current;

            // Each run of kanji is a word with a reading; the rest are words without.
            AnnotatedLine ann;
            ann.text = line.text;
            std::vector<std::pair<std::size_t, std::size_t>> runs;
            for (std::size_t i = 0; i < cps.size();)
            {
                std::size_t j = i + 1;
                while (j < cps.size() && isKanji(cps[j]) == isKanji(cps[i]))
                {
                    ++j;
                }
                WordMark word;
                word.beginCp = i;
                word.endCp = j;
                word.entryId = static_cast<uint64_t>(ann.words.size() + 1); // a dictionary word: underlined
                if (isKanji(cps[i]))
                {
                    word.ruby.push_back({i, j, "run" + std::to_string(runs.size())});
                    runs.emplace_back(i, j);
                }
                ann.words.push_back(word);
                i = j;
            }
            const std::unordered_map<uint64_t, AnnotatedLine> annotations{{line.id, ann}};
            LayerChoice layers;
            layers.furigana = true;
            layers.boundaries = true;
            const LensFrame frame = layoutLens(monitor, {&line}, annotations, layers);

            float inkTop = 1e9f, inkBottom = -1e9f;
            for (const Ink &g : d.glyphs)
            {
                if (g.any)
                {
                    inkTop = std::min(inkTop, g.top + kOriginY);
                    inkBottom = std::max(inkBottom, g.bottom + kOriginY);
                }
            }
            const float glyph = static_cast<float>(px);
            for (const DrawnMark &mark : frame.marks)
            {
                if (mark.kind == MarkKind::Reading)
                {
                    ++readings;
                    const std::size_t r = static_cast<std::size_t>(std::stoi(mark.text.substr(3)));
                    const auto [b, e] = runs[r];
                    float left = 1e9f, right = -1e9f;
                    for (std::size_t k = b; k < e; ++k)
                    {
                        left = std::min(left, d.glyphs[k].left + kOriginX);
                        right = std::max(right, d.glyphs[k].right + kOriginX);
                    }
                    const float off = std::fabs((mark.x0 + mark.x1) / 2.0f - (left + right) / 2.0f);
                    worst = std::max(worst, off / glyph);
                    centred += off <= glyph / 4.0f ? 1 : 0;
                    readingOverInk += mark.y1 > inkTop ? 1 : 0;
                    if (mark.y1 > inkTop)
                    {
                        const auto band = glyphBand(line);
                        std::cout << "[  INFO  ] reading over ink by " << mark.y1 - inkTop << " px; ink " << inkTop
                                  << ".." << inkBottom << ", measured glyph band " << band.first << ".." << band.second
                                  << ", box " << line.bounds.y << ".." << line.bounds.y + line.bounds.height
                                  << ", glyph size " << line.glyphSize << "\n";
                    }
                }
                else if (mark.kind == MarkKind::Underline)
                {
                    ++underlines;
                    underlineOverInk += mark.y0 < inkBottom ? 1 : 0;
                }
            }
        }
        std::cout << "[  INFO  ] " << scale << " (" << px << " px): " << lines << " line(s) read as drawn; " << centred
                  << " of " << readings << " readings centred within a quarter glyph (worst " << worst * 100.0f
                  << " % of a glyph); readings over the ink: " << readingOverInk
                  << "; underlines over the ink: " << underlineOverInk << " of " << underlines << "\n";
        EXPECT_GT(readings, 0) << scale;
        EXPECT_EQ(centred, readings) << scale;
        EXPECT_EQ(readingOverInk, 0) << scale;
        EXPECT_EQ(underlineOverInk, 0) << scale;
    }
    FT_Done_Face(face);
    FT_Done_FreeType(library);
}

#endif // KAIWA_HAS_PADDLEOCR
