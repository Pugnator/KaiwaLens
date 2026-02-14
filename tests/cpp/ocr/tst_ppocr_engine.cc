/// @file tst_ppocr_engine.cc
/// @brief Integration test for PaddleOCREngine via the IOCREngine interface.
///
/// Exercises the full recognize() pipeline on real ONNX models
/// and verifies: result count, confidence, polygons, text content.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>
#include <filesystem>
#include <iostream>
#include <opencv2/imgcodecs.hpp>

#include "ocr/paddleocr_engine.hpp"

namespace fs = std::filesystem;

#ifndef PPOCR_MODEL_DIR
#define PPOCR_MODEL_DIR "models/ppocr"
#endif
#ifndef OCR_TEST_DATA_DIR
#define OCR_TEST_DATA_DIR "tests/data"
#endif

static const std::string kModelDir  = PPOCR_MODEL_DIR;
static const std::string kTestData  = OCR_TEST_DATA_DIR;

static const std::string kDetModel  = kModelDir + "/det.onnx";
static const std::string kRecModel  = kModelDir + "/rec.onnx";
static const std::string kDict      = kModelDir + "/japan_dict.txt";
static const std::string kTestImage = kTestData + "/ocr_test.png";

#define SKIP_IF_NO_MODELS()                                               \
    do {                                                                  \
        if (!fs::exists(kDetModel) || !fs::exists(kRecModel) ||          \
            !fs::exists(kDict)) {                                         \
            GTEST_SKIP() << "ONNX models not found at " << kModelDir;    \
        }                                                                 \
    } while (0)

#define SKIP_IF_NO_IMAGE()                                                \
    do {                                                                  \
        if (!fs::exists(kTestImage)) {                                    \
            GTEST_SKIP() << "Test image not found: " << kTestImage;      \
        }                                                                 \
    } while (0)

// ──────────────────────────────────────────────────────────────────────
// Test: recognize() returns results for Japanese test image.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizeReturnsResults) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;
    cfg.det_thresh     = 0.3f;
    cfg.rec_thresh     = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    auto result = engine.recognize(img);

    ASSERT_GE(result.items.size(), 1u)
        << "Should detect at least 1 text region";

    std::cout << "[  INFO  ] recognize() returned "
              << result.items.size() << " items in "
              << result.elapsed_ms << " ms\n";
}

// ──────────────────────────────────────────────────────────────────────
// Test: at least 1 result has confidence > 0.5
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, ConfidenceAboveHalf) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;
    cfg.det_thresh     = 0.3f;
    cfg.rec_thresh     = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img);
    ASSERT_FALSE(result.items.empty());

    bool found_high = false;
    for (const auto& item : result.items) {
        if (item.confidence > 0.5f) {
            found_high = true;
            break;
        }
    }
    EXPECT_TRUE(found_high) << "At least one result should have confidence > 0.5";
}

// ──────────────────────────────────────────────────────────────────────
// Test: bounding polygon has 4 points per result
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, PolygonFourPoints) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;
    cfg.det_thresh     = 0.3f;
    cfg.rec_thresh     = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img);
    ASSERT_FALSE(result.items.empty());

    for (size_t i = 0; i < result.items.size(); ++i) {
        EXPECT_EQ(result.items[i].polygon.size(), 4u)
            << "Item " << i << " should have 4 polygon points";
    }
}

// ──────────────────────────────────────────────────────────────────────
// Test: recognized text matches expected content (fuzzy: at least one
//       item contains text with known Japanese characters).
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizedTextFuzzyMatch) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;
    cfg.det_thresh     = 0.3f;
    cfg.rec_thresh     = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img);
    ASSERT_FALSE(result.items.empty());

    // Look for known substrings that should appear:
    // "東京" (Tokyo) and "行" (go/iku) are in the test image
    bool found_tokyo = false;
    bool found_iku   = false;
    for (const auto& item : result.items) {
        // 東京 in UTF-8
        if (item.text.find("\xe6\x9d\xb1\xe4\xba\xac") != std::string::npos)
            found_tokyo = true;
        // 行 in UTF-8
        if (item.text.find("\xe8\xa1\x8c") != std::string::npos)
            found_iku = true;
    }
    EXPECT_TRUE(found_tokyo) << "Expected to find '東京' in at least one result";
    EXPECT_TRUE(found_iku)   << "Expected to find '行' in at least one result";
}

// ──────────────────────────────────────────────────────────────────────
// Test: tests skip gracefully when models not found.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, SkipWhenModelsNotFound) {
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = "/nonexistent/path/det.onnx";
    cfg.rec_model_path = "/nonexistent/path/rec.onnx";
    cfg.dict_path      = "/nonexistent/path/dict.txt";

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    EXPECT_FALSE(engine.init());
    EXPECT_FALSE(engine.isReady());
}

// ──────────────────────────────────────────────────────────────────────
// Test: recognizeRaw() works with raw BGR pixel data.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, RecognizeRawWorks) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());
    ASSERT_TRUE(img.isContinuous()) << "Expected continuous memory layout";

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;
    cfg.det_thresh     = 0.3f;
    cfg.rec_thresh     = 0.3f;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    auto result = engine.recognizeRaw(
        img.data, img.cols, img.rows, static_cast<int>(img.step));
    EXPECT_GE(result.items.size(), 1u);
}

// ──────────────────────────────────────────────────────────────────────
// Test: lastInferenceMs() is updated after recognize()
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCREngine, LastInferenceMsTracked) {
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path      = kDict;
    cfg.cpu_threads    = 2;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    EXPECT_DOUBLE_EQ(engine.lastInferenceMs(), 0.0);

    engine.recognize(img);
    EXPECT_GT(engine.lastInferenceMs(), 0.0)
        << "lastInferenceMs should be updated after recognize()";
    std::cout << "[  INFO  ] Last inference: " << engine.lastInferenceMs() << " ms\n";
}

#endif // KAIWA_HAS_PADDLEOCR
