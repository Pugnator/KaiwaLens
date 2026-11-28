/// @file tst_screen_text_capture.cc
/// @brief Spec 067 T070, SC-005: what the screen text cache holds for a page
/// is what a capture of the same place reads.
///
/// The cache reads a monitor in bands and grows a read where a line touches
/// its edge (research R4), so a line can be read in a different crop than a
/// capture of it would be. Each OCR corpus page is placed in a larger blank
/// "monitor", read through SessionCore with the real engine as the session
/// reads it, and its lines are compared with a capture of the page's own
/// rectangle, both through the line rule the word boxes use
/// (PopupText::judgeLines). The card is built from the line's text, so the
/// same text is the same lookup: the share of characters that agree is
/// SC-005's measure, asserted at 99 % [H] over the corpus.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>

#include "kaiwa/platform/capture.hh"
#include "ocr/image_utils.hh"
#include "ocr/paddleocr_engine.hh"
#include "ocr/png_read.hh"
#include "popup_text.hh"
#include "screen_text/session_core.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <iostream>
#include <string>
#include <vector>

#ifndef PPOCR_MODEL_DIR
#define PPOCR_MODEL_DIR "models/ppocr"
#endif
#ifndef OCR_TEST_DATA_DIR
#define OCR_TEST_DATA_DIR "tests/data"
#endif

using namespace Kaiwa::ScreenText;

namespace
{
const std::string kModels = PPOCR_MODEL_DIR;
const std::string kData = OCR_TEST_DATA_DIR;

std::u32string codePoints(const std::string &utf8)
{
    std::u32string out;
    for (std::size_t i = 0; i < utf8.size();)
    {
        const auto c = static_cast<unsigned char>(utf8[i]);
        const int32_t n = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : 4;
        char32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
        for (int32_t k = 1; k < n && i + k < utf8.size(); ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        out.push_back(cp);
        i += static_cast<std::size_t>(n);
    }
    return out;
}

std::size_t editDistance(const std::u32string &a, const std::u32string &b)
{
    std::vector<std::size_t> row(b.size() + 1);
    for (std::size_t j = 0; j <= b.size(); ++j)
    {
        row[j] = j;
    }
    for (std::size_t i = 1; i <= a.size(); ++i)
    {
        std::size_t diagonal = row[0];
        row[0] = i;
        for (std::size_t j = 1; j <= b.size(); ++j)
        {
            const std::size_t up = row[j];
            row[j] = std::min({row[j] + 1, row[j - 1] + 1, diagonal + (a[i - 1] == b[j - 1] ? 0 : 1)});
            diagonal = up;
        }
    }
    return row[b.size()];
}

/// The texts the word boxes would show for @p items, sorted, joined.
std::u32string shownText(const std::vector<Kaiwa::OCR::OCRTextResult> &items)
{
    std::vector<PopupText::TextBox> boxes;
    std::vector<std::string> texts;
    std::vector<float> confidences;
    for (const auto &item : items)
    {
        std::vector<std::pair<float, float>> corners;
        for (const auto &p : item.polygon)
        {
            corners.emplace_back(p.x, p.y);
        }
        boxes.push_back(PopupText::boxAround(corners));
        boxes.back().vertical = item.vertical;
        texts.push_back(item.text);
        confidences.push_back(item.confidence);
    }
    const auto verdicts = PopupText::judgeLines(boxes, texts, confidences, true);
    std::vector<std::string> shown;
    for (std::size_t i = 0; i < items.size(); ++i)
    {
        if (verdicts[i] == PopupText::LineVerdict::Shown && items[i].polygon.size() >= 4)
        {
            shown.push_back(items[i].text);
        }
    }
    std::sort(shown.begin(), shown.end());
    std::string joined;
    for (const auto &s : shown)
    {
        joined += s;
    }
    return codePoints(joined);
}

/// A white monitor @p margin wider than @p page on every side, the page in it.
Kaiwa::Platform::Image monitorWith(const Kaiwa::OCR::Raster::Image &page, int32_t margin)
{
    Kaiwa::Platform::Image m;
    m.width = page.width + 2 * margin;
    m.height = page.height + 2 * margin;
    m.stride = m.width * 4;
    m.pixels.assign(static_cast<std::size_t>(m.stride) * static_cast<std::size_t>(m.height), 255);
    const Kaiwa::OCR::Raster::ImageView view = page.view();
    for (int32_t y = 0; y < page.height; ++y)
    {
        for (int32_t x = 0; x < page.width; ++x)
        {
            const uint8_t *src = view.row(y) + static_cast<std::size_t>(x) * static_cast<std::size_t>(view.channels);
            uint8_t *dst = m.pixels.data() + static_cast<std::size_t>(y + margin) * m.stride +
                           static_cast<std::size_t>(x + margin) * 4;
            dst[0] = src[0], dst[1] = src[1], dst[2] = src[2], dst[3] = 255;
        }
    }
    return m;
}
} // namespace

TEST(ScreenTextCache, MatchesCapture)
{
    if (!std::filesystem::exists(kModels + "/det.onnx"))
    {
        GTEST_SKIP() << "no OCR models under " << kModels;
    }
    Kaiwa::OCR::PaddleOCRConfig config;
    config.det_model_path = kModels + "/det.onnx";
    config.rec_model_path = kModels + "/rec.onnx";
    config.dict_path = kModels + "/japan_dict.txt";
    config.cpu_threads = 4;
    Kaiwa::OCR::PaddleOCREngine engine(config);
    ASSERT_TRUE(engine.init());

    constexpr int32_t kMargin = 120;
    std::size_t characters = 0;
    std::size_t differing = 0;
    for (const char *name : {"article_dense", "large_text", "large_text2", "subtitle_line", "tategaki"})
    {
        const auto page = Kaiwa::OCR::readPngAsBgr(kData + "/ocr/" + name + "/image.png");
        if (page.empty())
        {
            continue;
        }
        // A capture of the page's rectangle.
        const std::u32string captured = shownText(engine.recognize(page.view()).items);

        // The cache reading the monitor the page is on.
        SessionCore core(std::chrono::milliseconds(0));
        const auto now = SessionCore::Clock::now();
        Kaiwa::Platform::ScreenStream::Frame frame;
        frame.image = monitorWith(page, kMargin);
        frame.sequence = 1;
        core.onFrame(std::move(frame), now);
        int32_t reads = 0;
        while (auto read = core.nextRead({kMargin, kMargin}, now))
        {
            ++reads;
            const auto image = Kaiwa::OCR::captureToImage(read->crop);
            const auto result = engine.recognize(image.view());
            core.onResult(
                read->jobId,
                SessionCore::linesFrom(result.items, read->crop.originX, read->crop.originY, read->crop.scale, now), {},
                now);
            ASSERT_LT(reads, 200) << name << ": the reads never end";
        }
        std::vector<Kaiwa::OCR::OCRTextResult> cached;
        for (const CacheLine *line : core.cache().linesIn({kMargin, kMargin, page.width, page.height}))
        {
            Kaiwa::OCR::OCRTextResult item;
            item.text = line->text;
            item.confidence = line->confidence;
            item.vertical = line->vertical;
            for (const Point &p : line->polygon)
            {
                item.polygon.push_back({static_cast<float>(p.x), static_cast<float>(p.y)});
            }
            cached.push_back(std::move(item));
        }
        const std::u32string fromCache = shownText(cached);
        const std::size_t distance = editDistance(captured, fromCache);
        if (distance > 0)
        {
            const auto show = [](const std::vector<Kaiwa::OCR::OCRTextResult> &items)
            {
                std::string s;
                for (const auto &i : items)
                {
                    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
                    for (const auto &p : i.polygon)
                    {
                        minX = std::min(minX, p.x), minY = std::min(minY, p.y);
                        maxX = std::max(maxX, p.x), maxY = std::max(maxY, p.y);
                    }
                    s += "    [" + std::to_string(static_cast<int32_t>(minX)) + "," +
                         std::to_string(static_cast<int32_t>(minY)) + " " +
                         std::to_string(static_cast<int32_t>(maxX - minX)) + "x" +
                         std::to_string(static_cast<int32_t>(maxY - minY)) + (i.vertical ? " v" : "") + "] " + i.text +
                         "\n";
                }
                return s;
            };
            std::cout << "[  INFO  ] " << name << " captured (page coordinates):\n"
                      << show(engine.recognize(page.view()).items) << "[  INFO  ] " << name
                      << " in the cache (monitor coordinates, page at +" << kMargin << "):\n"
                      << show(cached);
        }
        characters += captured.size();
        differing += distance;
        std::cout << "[  INFO  ] " << name << ": " << reads << " read(s), " << captured.size()
                  << " character(s) captured, " << distance << " differ in the cache\n";
    }
    ASSERT_GT(characters, 0u) << "no corpus page found under " << kData << "/ocr";
    const double agreement = 1.0 - static_cast<double>(differing) / static_cast<double>(characters);
    std::cout << "[  INFO  ] the cache agrees with a capture on " << agreement * 100.0 << " % of characters\n";
    EXPECT_GE(agreement, 0.99);
}

#endif // KAIWA_HAS_PADDLEOCR
