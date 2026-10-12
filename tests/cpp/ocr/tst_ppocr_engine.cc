#include <cstdint>
/// @file tst_ppocr_engine.cc
/// @brief Integration test for PaddleOCREngine via the IOCREngine interface.
///
/// Exercises the full recognize() pipeline on real ONNX models
/// and verifies: result count, confidence, polygons, text content.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>
#include <filesystem>
#include <iostream>
#include "ocr/png_read.hh"
#include "ocr/preprocess.hh"

#include "ocr/paddleocr_engine.hh"

namespace fs = std::filesystem;

#ifndef PPOCR_MODEL_DIR
#define PPOCR_MODEL_DIR "models/ppocr"
#endif
#ifndef OCR_TEST_DATA_DIR
#define OCR_TEST_DATA_DIR "tests/data"
#endif

static const std::string kModelDir = PPOCR_MODEL_DIR;
static const std::string kTestData = OCR_TEST_DATA_DIR;

static const std::string kDetModel = kModelDir + "/det.onnx";
static const std::string kRecModel = kModelDir + "/rec.onnx";
static const std::string kDict = kModelDir + "/japan_dict.txt";
static const std::string kTestImage = kTestData + "/ocr_test.png";

#define SKIP_IF_NO_MODELS()                                                                                            \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!fs::exists(kDetModel) || !fs::exists(kRecModel) || !fs::exists(kDict))                                    \
        {                                                                                                              \
            GTEST_SKIP() << "ONNX models not found at " << kModelDir;                                                  \
        }                                                                                                              \
    } while (0)

#define SKIP_IF_NO_IMAGE()                                                                                             \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!fs::exists(kTestImage))                                                                                   \
        {                                                                                                              \
            GTEST_SKIP() << "Test image not found: " << kTestImage;                                                    \
        }                                                                                                              \
    } while (0)

// ──────────────────────────────────────────────────────────────────────
// Test: recognize() returns results for Japanese test image.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizeReturnsResults)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    auto result = engine.recognize(img.view());

    ASSERT_GE(result.items.size(), 1u) << "Should detect at least 1 text region";

    std::cout << "[  INFO  ] recognize() returned " << result.items.size() << " items in " << result.elapsed_ms
              << " ms\n";
}

// ──────────────────────────────────────────────────────────────────────
// Test: at least 1 result has confidence > 0.5
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, ConfidenceAboveHalf)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img.view());
    ASSERT_FALSE(result.items.empty());

    bool found_high = false;
    for (const auto &item : result.items)
    {
        if (item.confidence > 0.5f)
        {
            found_high = true;
            break;
        }
    }
    EXPECT_TRUE(found_high) << "At least one result should have confidence > 0.5";
}

// ──────────────────────────────────────────────────────────────────────
// Test: bounding polygon has 4 points per result
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, PolygonFourPoints)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img.view());
    ASSERT_FALSE(result.items.empty());

    for (size_t i = 0; i < result.items.size(); ++i)
    {
        EXPECT_EQ(result.items[i].polygon.size(), 4u) << "Item " << i << " should have 4 polygon points";
    }
}

// ──────────────────────────────────────────────────────────────────────
// Test: recognized text matches expected content (fuzzy: at least one
//       item contains text with known Japanese characters).
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizedTextFuzzyMatch)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img.view());
    ASSERT_FALSE(result.items.empty());

    // Look for known substrings that should appear:
    // "東京" (Tokyo) and "行" (go/iku) are in the test image
    bool found_tokyo = false;
    bool found_iku = false;
    for (const auto &item : result.items)
    {
        // 東京 in UTF-8
        if (item.text.find("\xe6\x9d\xb1\xe4\xba\xac") != std::string::npos)
        {
            found_tokyo = true;
        }
        // 行 in UTF-8
        if (item.text.find("\xe8\xa1\x8c") != std::string::npos)
        {
            found_iku = true;
        }
    }
    EXPECT_TRUE(found_tokyo) << "Expected to find '東京' in at least one result";
    EXPECT_TRUE(found_iku) << "Expected to find '行' in at least one result";
}

// ──────────────────────────────────────────────────────────────────────
// Test: tests skip gracefully when models not found.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, SkipWhenModelsNotFound)
{
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = "/nonexistent/path/det.onnx";
    cfg.rec_model_path = "/nonexistent/path/rec.onnx";
    cfg.dict_path = "/nonexistent/path/dict.txt";

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    EXPECT_FALSE(engine.init());
    EXPECT_FALSE(engine.isReady());
}

// ──────────────────────────────────────────────────────────────────────
// Test: recognizeRaw() works with raw BGR pixel data.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizeRawWorks)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    auto result = engine.recognizeRaw(img.px.data(), img.width, img.height, img.width * 3);
    EXPECT_GE(result.items.size(), 1u);
}

// ──────────────────────────────────────────────────────────────────────
// Test: lastInferenceMs() is updated after recognize()
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, LastInferenceMsTracked)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    EXPECT_DOUBLE_EQ(engine.lastInferenceMs(), 0.0);

    engine.recognize(img.view());
    EXPECT_GT(engine.lastInferenceMs(), 0.0) << "lastInferenceMs should be updated after recognize()";
    std::cout << "[  INFO  ] Last inference: " << engine.lastInferenceMs() << " ms\n";
}

// ──────────────────────────────────────────────────────────────────────
// Test: vertical Japanese text is detected and recognised.
//
// Test image: "心に、京都を。" written vertically.
// The detection model should find at least 1 region, and the
// recognition pipeline should produce Japanese characters after
// the vertical-crop rotation.
// ──────────────────────────────────────────────────────────────────────
static const std::string kVerticalImage = kTestData + "/ocr_test_vertical.png";

#define SKIP_IF_NO_VERTICAL_IMAGE()                                                                                    \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!fs::exists(kVerticalImage))                                                                               \
        {                                                                                                              \
            GTEST_SKIP() << "Vertical test image not found: " << kVerticalImage;                                       \
        }                                                                                                              \
    } while (0)

TEST(PPOCREngine, VerticalTextDetected)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_VERTICAL_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kVerticalImage);
    ASSERT_FALSE(img.empty()) << "Failed to load vertical test image";

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.2f;
    cfg.rec_thresh = 0.1f; // Low to capture all for diagnostics

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    auto result = engine.recognize(img.view());

    std::cout << "[  INFO  ] Vertical image: " << result.items.size() << " items in " << result.elapsed_ms << " ms\n";
    for (size_t i = 0; i < result.items.size(); ++i)
    {
        const auto &it = result.items[i];
        std::cout << "[  INFO  ]   [" << i << "] \"" << it.text << "\"  conf=" << it.confidence;
        if (it.polygon.size() >= 4)
        {
            float w = std::abs(it.polygon[1].x - it.polygon[0].x);
            float h = std::abs(it.polygon[3].y - it.polygon[0].y);
            std::cout << "  box=" << w << "x" << h;
        }
        std::cout << "\n";
    }

    ASSERT_GE(result.items.size(), 1u) << "Should detect at least 1 text region in the vertical image";

    // Verify the detected region is vertically oriented (H > W)
    bool has_vertical_box = false;
    for (const auto &it : result.items)
    {
        if (it.polygon.size() >= 4)
        {
            float w = std::abs(it.polygon[1].x - it.polygon[0].x);
            float h = std::abs(it.polygon[3].y - it.polygon[0].y);
            if (h > w * 1.2f)
            {
                has_vertical_box = true;
                break;
            }
        }
    }
    EXPECT_TRUE(has_vertical_box) << "At least one detected region should be vertically oriented";
}

TEST(PPOCREngine, VerticalTextRecognised)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_VERTICAL_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kVerticalImage);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.2f;
    cfg.rec_thresh = 0.1f; // Low threshold for artistic/calligraphic text

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img.view());
    ASSERT_FALSE(result.items.empty());

    // The image contains 心に、京都を。in artistic calligraphy.
    // PP-OCR may not perfectly recognise stylised text, but after the
    // vertical-crop rotation fix the pipeline should at least produce
    // non-empty Japanese text rather than empty/garbage output.
    bool has_text = false;
    for (const auto &item : result.items)
    {
        if (!item.text.empty())
        {
            has_text = true;
            // Verify text contains multi-byte (Japanese) characters,
            // not just ASCII noise.
            bool has_japanese = false;
            for (const char raw : item.text)
            {
                const auto c = static_cast<uint8_t>(raw);
                if (c >= 0x80)
                {
                    has_japanese = true;
                    break;
                }
            }
            EXPECT_TRUE(has_japanese) << "Recognised text should contain Japanese characters, got: \"" << item.text
                                      << "\"";
        }
    }
    EXPECT_TRUE(has_text) << "At least one result should have non-empty text";
}

TEST(PPOCREngine, VerticalReflowPreservesGlyphsAndTurnsSlenderStrokes)
{
    using namespace Kaiwa::OCR;
    for (const uint8_t background : {uint8_t{255}, uint8_t{0}})
    {
        Raster::Image column(16, 40, 3);
        std::fill(column.px.begin(), column.px.end(), background);
        const uint8_t ink = 255 - background;
        for (int y = 2; y < 10; ++y)
        {
            for (int x = 4; x < 12; ++x)
            {
                std::fill_n(column.row(y) + x * 3, 3, ink);
            }
        }
        for (int y = 20; y < 32; ++y)
        {
            std::fill_n(column.row(y) + 7 * 3, 3, ink);
        }
        const auto line = reflowVerticalText(column.view());
        ASSERT_EQ(line.width, 32);
        ASSERT_EQ(line.height, 16);
        EXPECT_EQ(line.row(4)[4 * 3], ink);
        EXPECT_EQ(line.row(7)[18 * 3], ink);
        EXPECT_EQ(line.row(6)[18 * 3], background);
        EXPECT_EQ(line.row(0)[0], background);
    }
}

TEST(PPOCREngine, VerticalReflowFallsBackForTouchingRuns)
{
    using namespace Kaiwa::OCR;
    Raster::Image column(8, 32, 3);
    std::fill(column.px.begin(), column.px.end(), 255);
    for (int y = 1; y < 30; ++y)
    {
        std::fill_n(column.row(y) + 3 * 3, 3, 0);
    }
    const auto line = reflowVerticalText(column.view());
    const auto rotated = Raster::rotateQuarterCounterClockwise(column.view());
    EXPECT_EQ(line.width, rotated.width);
    EXPECT_EQ(line.height, rotated.height);
    EXPECT_EQ(line.px, rotated.px);
}

TEST(PPOCREngine, VerticalGlyphsKeepLongMarksAndSmallKana)
{
    SKIP_IF_NO_MODELS();
    const auto imagePath = kTestData + "/ocr/tategaki/image.png";
    ASSERT_TRUE(fs::exists(imagePath));
    const auto image = Kaiwa::OCR::readPngAsBgr(imagePath);
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    const auto result = engine.recognize(image.view());
    for (const auto &expected : {"\xe3\x83\xaf\xe3\x83\xbc\xe3\x83\xab\xe3\x83\x89\xe3\x83\xbb\xe3\x83\xaf\xe3\x82\xa4"
                                 "\xe3\x83\x89\xe3\x83\xbb",
                                 "\xe3\x82\xa6\xe3\x82\xa7\xe3\x83\x83\xe3\x83\x96\xe3\x82\x92\xe4\xb8\x96\xe7\x95\x8c"
                                 "\xe4\xb8\xad\xe3\x81\xab\xe5\xba\x83\xe3\x81\x92",
                                 "\xe3\x81\xbe\xe3\x81\x97\xe3\x82\x87\xe3\x81\x86\xe3\x80\x82"})
    {
        bool found = false;
        for (const auto &item : result.items)
        {
            found = found || item.text == expected;
        }
        EXPECT_TRUE(found) << "Missing corrected vertical line: " << expected;
    }
}

TEST(PPOCREngine, VerticalMixedRunTurnsTogetherAndPreservesUprightCells)
{
    using namespace Kaiwa::OCR;
    for (const uint8_t background : {uint8_t{255}, uint8_t{0}})
    {
        Raster::Image column(24, 96, 3);
        std::fill(column.px.begin(), column.px.end(), background);
        const uint8_t ink = 255 - background;
        const auto rectangle = [&](int left, int top, int width, int height)
        {
            for (int y = top; y < top + height; ++y)
            {
                std::fill_n(column.row(y) + left * 3, width * 3, ink);
            }
        };
        rectangle(3, 2, 18, 20);  // upright glyph
        rectangle(4, 34, 16, 20); // tall neighbour in sideways run
        rectangle(4, 57, 16, 10);
        rectangle(4, 70, 16, 12);
        rectangle(15, 88, 5, 5); // small punctuation remains upright
        const auto mixed = reflowVerticalText(column.view());
        const auto upright = reflowVerticalText(column.view(), false);
        EXPECT_EQ(mixed.width, 96); // 24 + 48 contiguous run + 24
        EXPECT_EQ(mixed.height, 24);
        EXPECT_EQ(upright.width, 120);
        EXPECT_EQ(mixed.row(2)[3 * 3], ink);
        // Rotation keeps the three original gaps and all foreground pixels.
        EXPECT_EQ(std::count(mixed.px.begin(), mixed.px.end(), ink),
                  std::count(column.px.begin(), column.px.end(), ink));
    }
}

TEST(PPOCREngine, VerticalMixedLatinRealPixelsAtDifferentScales)
{
    SKIP_IF_NO_MODELS();
    using namespace Kaiwa::OCR;
    const auto original = readPngAsBgr(kTestData + "/ocr/tategaki/image.png");
    ASSERT_FALSE(original.empty());
    PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    const std::string expected = "\xe5\x9b\xbd\xe9\x9a\x9b\xe5\x8c\x96\xe6\xb4\xbb\xe5\x8b\x95W3C\xe3\x80\x82";
    for (float scale : {1.f, 1.5f, 2.f})
    {
        const auto image =
            Raster::resizeBilinear(original.view(), static_cast<int>(static_cast<float>(original.width) * scale),
                                   static_cast<int>(static_cast<float>(original.height) * scale));
        const auto result = engine.recognize(image.view());
        bool found = false;
        for (const auto &item : result.items)
        {
            if (item.text == expected)
            {
                found = true;
                EXPECT_TRUE(item.vertical);
                EXPECT_EQ(item.polygon.size(), 4);
                for (const auto &point : item.polygon)
                {
                    EXPECT_GE(point.x, 0);
                    EXPECT_LT(point.x, image.width);
                    EXPECT_GE(point.y, 0);
                    EXPECT_LT(point.y, image.height);
                }
            }
        }
        EXPECT_TRUE(found) << "scale=" << scale;
    }
}

#endif // KAIWA_HAS_PADDLEOCR
