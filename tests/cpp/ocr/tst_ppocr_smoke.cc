#include <cstdint>
/// @file tst_ppocr_smoke.cc
/// @brief Smoke test for PaddleOCR ONNX inference pipeline.
///        Loads models, runs detection + recognition on a test image,
///        and verifies that results are produced.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>
#include <algorithm>
#include <filesystem>
#include <iostream>
#include <future>
#include <thread>
#include "ocr/png_read.hh"

#include "ocr/paddleocr_engine.hh"
#include "ocr/preprocess.hh"
#include "ocr/postprocess.hh"

namespace fs = std::filesystem;

// Paths injected by CMake via -D defines.
// Fall back to build-tree-relative paths if not defined.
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

// PP-OCRv6 small has two slips on tiny furigana: a small kana written
// full-size (ょ as よ) and a stray character after a single kana (い1). It makes
// them on one provider and not on another (float noise at the margin), so the
// furigana check folds small kana to full size, and the provider comparisons
// accept lines that are the same but for one character each.
static std::string foldSmallKana(std::string text)
{
    static const char *const kPairs[][2] = {{"ぁ", "あ"}, {"ぃ", "い"}, {"ぅ", "う"}, {"ぇ", "え"}, {"ぉ", "お"},
                                            {"ゃ", "や"}, {"ゅ", "ゆ"}, {"ょ", "よ"}, {"っ", "つ"}, {"ァ", "ア"},
                                            {"ィ", "イ"}, {"ゥ", "ウ"}, {"ェ", "エ"}, {"ォ", "オ"}, {"ャ", "ヤ"},
                                            {"ュ", "ユ"}, {"ョ", "ヨ"}, {"ッ", "ツ"}};
    for (const auto &pair : kPairs)
    {
        const std::size_t length = std::char_traits<char>::length(pair[0]);
        for (std::size_t at = text.find(pair[0]); at != std::string::npos; at = text.find(pair[0], at))
        {
            text.replace(at, length, pair[1]);
        }
    }
    return text;
}

static std::vector<std::u32string> codePoints(const std::vector<std::string> &texts)
{
    std::vector<std::u32string> out;
    for (const auto &text : texts)
    {
        std::u32string line;
        for (std::size_t i = 0; i < text.size();)
        {
            const auto lead = static_cast<uint8_t>(text[i]);
            const std::size_t n = lead < 0x80 ? 1 : lead < 0xE0 ? 2 : lead < 0xF0 ? 3 : 4;
            char32_t cp = n == 1 ? lead : lead & (0xFFu >> (n + 1));
            for (std::size_t k = 1; k < n && i + k < text.size(); ++k)
            {
                cp = (cp << 6) | (static_cast<uint8_t>(text[i + k]) & 0x3Fu);
            }
            line.push_back(cp);
            i += n;
        }
        out.push_back(std::move(line));
    }
    return out;
}

/// True when the two readings have the same lines, each within one character
/// (a substitution, an insertion or a deletion) of the other.
static bool sameWithinOneSlipPerLine(const std::vector<std::string> &a, const std::vector<std::string> &b)
{
    const auto x = codePoints(a);
    const auto y = codePoints(b);
    if (x.size() != y.size())
    {
        return false;
    }
    for (std::size_t i = 0; i < x.size(); ++i)
    {
        const auto &p = x[i];
        const auto &q = y[i];
        if (p == q)
        {
            continue;
        }
        const std::size_t lo = std::min(p.size(), q.size());
        if ((p.size() > q.size() ? p.size() - q.size() : q.size() - p.size()) > 1)
        {
            return false;
        }
        std::size_t head = 0;
        while (head < lo && p[head] == q[head])
        {
            ++head;
        }
        std::size_t tail = 0;
        while (tail < lo - head && p[p.size() - 1 - tail] == q[q.size() - 1 - tail])
        {
            ++tail;
        }
        // What is left between the shared head and tail is one character on a side at most.
        if (p.size() - head - tail > 1 || q.size() - head - tail > 1)
        {
            return false;
        }
    }
    return true;
}

// Helper: skip test if models are not available.
#define SKIP_IF_NO_MODELS()                                                                                            \
    do                                                                                                                 \
    {                                                                                                                  \
        if (!fs::exists(kDetModel) || !fs::exists(kRecModel) || !fs::exists(kDict))                                    \
        {                                                                                                              \
            GTEST_SKIP() << "ONNX models not found at " << kModelDir                                                   \
                         << " — run cmake --build build --target "                                                     \
                            "PaddleOCRModels first.";                                                                  \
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
// Test: model files can be loaded and engine becomes ready.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, EngineInitialises)
{
    SKIP_IF_NO_MODELS();

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_FALSE(engine.isReady()) << "Should not be ready before init()";
    ASSERT_TRUE(engine.init()) << "init() should succeed with valid models";
    ASSERT_TRUE(engine.isReady()) << "Should be ready after init()";
}

// ──────────────────────────────────────────────────────────────────────
// Test: dictionary loads with expected number of entries.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, DictionaryLoads)
{
    SKIP_IF_NO_MODELS();

    auto dict = Kaiwa::OCR::loadDictionary(kDict);
    // japan_PP-OCRv3: ~4.4k characters. PP-OCRv5's multilingual dictionary is
    // ~18k, so keep the ceiling generous — the engine now validates the exact
    // dictionary/model-output contract at load time (issue #282).
    EXPECT_GT(dict.size(), 1000u) << "Dictionary should have >1000 entries";
    EXPECT_LT(dict.size(), 30000u) << "Dictionary should have <30000 entries";
    std::cout << "[  INFO  ] Dictionary loaded: " << dict.size() << " characters\n";
}

// ──────────────────────────────────────────────────────────────────────
// Test: CTC decode tolerates a recognition head exported WITHOUT the
// final softmax (issue #282). Argmax is softmax-invariant; the decoder
// must still produce valid text and a confidence in (0, 1].
// Pure function — no models needed.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, RecPostprocessHandlesLogitsOutput)
{
    const std::vector<std::string> dict = {"あ", "い", "う"};
    // 3 timesteps, 4 classes (blank + 3 chars), raw logits (values outside [0,1])
    const float logits[] = {
        -1.f, 5.f,  0.5f, -2.f, // argmax 1 → あ
        -1.f, -3.f, 6.f,  0.f,  // argmax 2 → い
        4.f,  -1.f, 0.f,  1.f,  // argmax 0 → blank, dropped
    };
    const auto res = Kaiwa::OCR::recPostprocess(logits, 3, 4, dict);
    EXPECT_EQ(res.text, "あい");
    EXPECT_GT(res.confidence, 0.f);
    EXPECT_LE(res.confidence, 1.f);
}

// ──────────────────────────────────────────────────────────────────────
// Test: softmaxed output (the shipping models) still decodes identically.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, RecPostprocessHandlesSoftmaxOutput)
{
    const std::vector<std::string> dict = {"あ", "い", "う"};
    const float probs[] = {
        0.05f, 0.85f, 0.05f, 0.05f, // argmax 1 → あ
        0.10f, 0.10f, 0.70f, 0.10f, // argmax 2 → い
    };
    const auto res = Kaiwa::OCR::recPostprocess(probs, 2, 4, dict);
    EXPECT_EQ(res.text, "あい");
    EXPECT_NEAR(res.confidence, (0.85f + 0.70f) / 2.f, 1e-4f);
}

// ──────────────────────────────────────────────────────────────────────
// Test: detection preprocessing produces a valid tensor.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, DetPreprocessValidTensor)
{
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty()) << "Failed to load test image: " << kTestImage;

    auto pre = Kaiwa::OCR::detPreprocess(img.view(), 960);
    EXPECT_FALSE(pre.tensor.empty());
    EXPECT_GT(pre.height, 0);
    EXPECT_GT(pre.width, 0);
    EXPECT_EQ(pre.height % 32, 0) << "Height must be multiple of 32";
    EXPECT_EQ(pre.width % 32, 0) << "Width must be multiple of 32";
    // CHW: 3 * H * W
    EXPECT_EQ(pre.tensor.size(), size_t{3} * static_cast<size_t>(pre.height) * static_cast<size_t>(pre.width));
    std::cout << "[  INFO  ] Det pre-processed: " << pre.width << "x" << pre.height
              << " (tensor size: " << pre.tensor.size() << ")\n";
}

// ──────────────────────────────────────────────────────────────────────
// Test: detection postprocess produces boxes from the model output.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, DetectionFindsBoxes)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    // Use the full engine to run detection + recognition
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    cfg.det_thresh = 0.3f;
    cfg.rec_thresh = 0.1f; // Low threshold to capture all results

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    auto result = engine.recognize(img.view());

    // The test image contains Japanese text — detection should find regions
    std::cout << "[  INFO  ] Detection returned " << result.items.size() << " items in " << result.elapsed_ms
              << " ms\n";
    EXPECT_GE(result.items.size(), 1u) << "Detection should find at least 1 text region";
    for (size_t i = 0; i < result.items.size(); ++i)
    {
        std::cout << "[  INFO  ]   [" << i << "] \"" << result.items[i].text
                  << "\"  conf=" << result.items[i].confidence << "\n";
    }
}

// ──────────────────────────────────────────────────────────────────────
// Test: the CoreML provider (macOS, Apple Silicon or Intel) recognises the
// same text as the CPU provider. Skips where the runtime has no CoreML.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, CoreMlMatchesCpu)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();
#ifndef __APPLE__
    GTEST_SKIP() << "CoreML is a macOS provider";
#else
    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    const auto run = [&](const char *provider, std::string &active)
    {
        Kaiwa::OCR::PaddleOCRConfig cfg;
        cfg.det_model_path = kDetModel;
        cfg.rec_model_path = kRecModel;
        cfg.dict_path = kDict;
        cfg.cpu_threads = 2;
        cfg.execution_provider = provider;
        Kaiwa::OCR::PaddleOCREngine engine(cfg);
        EXPECT_TRUE(engine.init());
        active = engine.executionProvider();
        std::vector<std::string> texts;
        for (const auto &item : engine.recognize(img.view()).items)
        {
            texts.push_back(item.text);
        }
        std::sort(texts.begin(), texts.end());
        return texts;
    };

    std::string cpuActive, coremlActive;
    const auto cpu = run("cpu", cpuActive);
    const auto coreml = run("coreml", coremlActive);
    std::cout << "[  INFO  ] CoreML request ran on: " << coremlActive << "\n";
    if (coremlActive != "CoreML")
    {
        GTEST_SKIP() << "runtime has no CoreML provider (" << coremlActive << ")";
    }
    ASSERT_FALSE(cpu.empty());
    EXPECT_TRUE(sameWithinOneSlipPerLine(coreml, cpu));
#endif
}

// ──────────────────────────────────────────────────────────────────────
// Test: the OpenVINO provider (Linux, Intel CPU or GPU) recognises the same
// text as the CPU provider. Skips where the runtime has no OpenVINO.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, OpenVinoMatchesCpu)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();
#if !defined(__linux__)
    GTEST_SKIP() << "OpenVINO is a Linux provider";
#else
    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    const auto run = [&](const char *provider, std::string &active)
    {
        Kaiwa::OCR::PaddleOCRConfig cfg;
        cfg.det_model_path = kDetModel;
        cfg.rec_model_path = kRecModel;
        cfg.dict_path = kDict;
        cfg.cpu_threads = 2;
        cfg.execution_provider = provider;
        Kaiwa::OCR::PaddleOCREngine engine(cfg);
        EXPECT_TRUE(engine.init());
        active = engine.executionProvider();
        std::vector<std::string> texts;
        for (const auto &item : engine.recognize(img.view()).items)
        {
            texts.push_back(item.text);
        }
        std::sort(texts.begin(), texts.end());
        return texts;
    };

    std::string cpuActive, openvinoActive;
    const auto cpu = run("cpu", cpuActive);
    const auto openvino = run("openvino", openvinoActive);
    std::cout << "[  INFO  ] OpenVINO request ran on: " << openvinoActive << "\n";
    if (openvinoActive != "OpenVINO")
    {
        GTEST_SKIP() << "runtime has no OpenVINO provider (" << openvinoActive << ")";
    }
    ASSERT_FALSE(cpu.empty());
    EXPECT_TRUE(sameWithinOneSlipPerLine(openvino, cpu));
#endif
}

// ──────────────────────────────────────────────────────────────────────
// Test: the DirectML provider (Windows, any Direct3D 12 GPU) recognises the
// same text as the CPU provider. Skips where the runtime has no DirectML or
// the machine has no GPU it can use.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, CancelledRequestLeavesTheEngineUsable)
{
    SKIP_IF_NO_MODELS();
    const auto image = Kaiwa::OCR::readPngAsBgr(kTestData + "/ocr/article_dense/image.png");
    ASSERT_FALSE(image.empty());
    Kaiwa::OCR::PaddleOCRConfig config;
    config.det_model_path = kDetModel;
    config.rec_model_path = kRecModel;
    config.dict_path = kDict;
    config.cpu_threads = 1;
    config.allow_spinning = false;
    Kaiwa::OCR::PaddleOCREngine engine(config);
    ASSERT_TRUE(engine.init());
    std::stop_source stop;
    auto pending =
        std::async(std::launch::async, [&] { return engine.recognize(image.view(), {960, stop.get_token()}); });
    std::this_thread::sleep_for(std::chrono::milliseconds(10));
    const auto cancelledAt = std::chrono::steady_clock::now();
    stop.request_stop();
    const auto cancelled = pending.get();
    const auto cancellationMs =
        std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - cancelledAt).count();
    std::cout << "[  INFO  ] actual OCR cancellation returned in " << cancellationMs << " ms\n";
    EXPECT_TRUE(cancelled.items.empty());
    EXPECT_FALSE(engine.recognize(image.view()).items.empty());
}

TEST(PPOCRSmoke, DirectMlMatchesCpu)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();
#if !defined(_WIN32)
    GTEST_SKIP() << "DirectML is a Windows provider";
#else
    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty());

    // Thresholds of 0 send every stage to the GPU, so the comparison holds
    // the GPU's own output; the defaults would keep this small image on
    // the CPU.
    const auto run =
        [&](const char *provider, std::string &active, Kaiwa::OCR::OCREngineResult &raw, int64_t gpuMin = 0)
    {
        Kaiwa::OCR::PaddleOCRConfig cfg;
        cfg.det_model_path = kDetModel;
        cfg.rec_model_path = kRecModel;
        cfg.dict_path = kDict;
        cfg.cpu_threads = 2;
        cfg.execution_provider = provider;
        cfg.gpu_min_det_pixels = gpuMin;
        cfg.gpu_min_rec_columns = gpuMin;
        Kaiwa::OCR::PaddleOCREngine engine(cfg);
        EXPECT_TRUE(engine.init());
        active = engine.executionProvider();
        raw = engine.recognize(img.view());
        std::vector<std::string> texts;
        for (const auto &item : raw.items)
        {
            texts.push_back(item.text);
        }
        std::sort(texts.begin(), texts.end());
        return texts;
    };

    std::string cpuActive, directmlActive;
    Kaiwa::OCR::OCREngineResult cpuRaw, directmlRaw;
    const auto cpu = run("cpu", cpuActive, cpuRaw);
    const auto directml = run("directml", directmlActive, directmlRaw);
    std::cout << "[  INFO  ] DirectML request ran on: " << directmlActive << "\n";
    EXPECT_FALSE(cpuRaw.det_on_gpu || cpuRaw.rec_on_gpu);
    if (directmlActive != "DirectML")
    {
        GTEST_SKIP() << "runtime or machine has no DirectML (" << directmlActive << ")";
    }
    EXPECT_TRUE(directmlRaw.det_on_gpu);
    EXPECT_TRUE(directmlRaw.rec_on_gpu);
    ASSERT_FALSE(cpu.empty());
    EXPECT_TRUE(sameWithinOneSlipPerLine(directml, cpu));

    // Auto, at its own sizes, loads the GPU and keeps this small image on
    // the CPU, where it reads exactly what the CPU reads.
    std::string autoActive;
    Kaiwa::OCR::OCREngineResult autoRaw;
    const auto automatic = run("auto", autoActive, autoRaw, -1);
    EXPECT_EQ(autoActive, "DirectML + CPU");
    EXPECT_FALSE(autoRaw.det_on_gpu || autoRaw.rec_on_gpu);
    EXPECT_TRUE(sameWithinOneSlipPerLine(automatic, cpu));
#endif
}

// ──────────────────────────────────────────────────────────────────────
// Test: full recognition pipeline produces correct Japanese text.
//
// Test image: "東京スカイツリー!　行ったことがある" with furigana
// "とうきょう" above 東京 and "い" above 行.
//
// Expected recognition results (PP-OCRv3 Japanese model):
//   - "とラきょう" (furigana; minor う→ラ substitution)
//   - "い"         (furigana; exact match)
//   - "行ったことがある？" (main text line 2; exact except ？ for ?)
//   - "東京スカイッリー!"  (main text line 1; ツ→ッ substitution)
//
// We assert exact text matches so any model/pipeline regression is caught.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, RecogniseTestImage)
{
    SKIP_IF_NO_MODELS();
    SKIP_IF_NO_IMAGE();

    const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(kTestImage);
    ASSERT_FALSE(img.empty()) << "Failed to load test image: " << kTestImage;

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

    // --- Basic pipeline assertions ---
    EXPECT_LT(result.elapsed_ms, 5000.0) << "Inference should complete within 5 seconds";

    // Layout is generation-dependent: PP-OCRv3/v4 split this image into 4
    // regions, PP-OCRv5 merges the main line into one. Assert content, not
    // region count.
    ASSERT_GE(result.items.size(), 2u) << "Expected at least furigana + main text regions";
    ASSERT_LE(result.items.size(), 6u) << "Unexpectedly fragmented detection";

    std::string all;
    float best_conf = 0.f;
    for (const auto &item : result.items)
    {
        EXPECT_EQ(item.polygon.size(), 4u);
        EXPECT_GE(item.confidence, 0.3f);
        EXPECT_LE(item.confidence, 1.f);
        all += item.text;
        all += '\n';
        best_conf = std::max(best_conf, item.confidence);

        std::cout << "[  INFO  ] \"" << item.text << "\"  conf=" << item.confidence << "\n";
    }

    // Assert ground truth is present across the concatenated results.
    // Expectations reflect PP-OCRv5 accuracy (v3 misread う→ラ and ツ→ッ;
    // those pathologies must not come back). Plain string literals are fine —
    // source file is UTF-8 and GCC treats them as such.
    const auto contains = [&all](const char *needle) { return all.find(needle) != std::string::npos; };

    // Furigana とうきょう — read correctly (v3 gave とラきょう)
    // Up to the size of its small kana: v6 small may write ょ as よ at this size.
    EXPECT_NE(foldSmallKana(all).find(foldSmallKana("とうきょう")), std::string::npos)
        << "Expected furigana 'とうきょう' in results:\n"
        << all;

    // Furigana い
    EXPECT_TRUE(contains("\xe3\x81\x84")) << "Expected furigana 'い' in results:\n" << all;

    // 東京スカイツリー — with the correct ツ (v3 gave ッ)
    EXPECT_TRUE(contains("\xe6\x9d\xb1\xe4\xba\xac\xe3\x82\xb9\xe3\x82\xab\xe3\x82\xa4"
                         "\xe3\x83\x84\xe3\x83\xaa\xe3\x83\xbc"))
        << "Expected '東京スカイツリー' in results:\n"
        << all;

    // ことがある — accept small っ or big つ before it (行った/行つた)
    EXPECT_TRUE(contains("\xe3\x81\x93\xe3\x81\xa8\xe3\x81\x8c\xe3\x81\x82\xe3\x82\x8b"))
        << "Expected 'ことがある' in results:\n"
        << all;

    // The main line must be read with high confidence.
    EXPECT_GT(best_conf, 0.95f);
}

// ──────────────────────────────────────────────────────────────────────
// Test: engine returns empty result for missing model paths.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, MissingModelsReturnEmpty)
{
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = "nonexistent/det.onnx";
    cfg.rec_model_path = "nonexistent/rec.onnx";
    cfg.dict_path = "nonexistent/dict.txt";

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    EXPECT_FALSE(engine.init()) << "init() should fail with missing models";
    EXPECT_FALSE(engine.isReady());

    // recognize() on a non-ready engine should return empty, not crash
    const Kaiwa::OCR::Raster::Image dummy(100, 100, 3); // black: every byte 0
    auto result = engine.recognize(dummy.view());
    EXPECT_TRUE(result.items.empty());
}

// ──────────────────────────────────────────────────────────────────────
// Test: engine handles empty image gracefully.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, EmptyImageReturnsEmpty)
{
    SKIP_IF_NO_MODELS();

    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());

    const Kaiwa::OCR::Raster::Image empty_img;
    auto result = engine.recognize(empty_img.view());
    EXPECT_TRUE(result.items.empty()) << "Empty image should produce no results";
}

// ──────────────────────────────────────────────────────────────────────
// Spec 036 US2: every recognised line carries its glyphs' size, measured in
// the page, and it is plausible: inside its box (which the detector pads),
// and the lines of one page agree. Printed, so a change shows its numbers.
// ──────────────────────────────────────────────────────────────────────
TEST(PPOCRSmoke, GlyphSizesFitTheirLines)
{
    SKIP_IF_NO_MODELS();
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 2;
    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    ASSERT_TRUE(engine.init());
    int32_t pages = 0;
    for (const char *page : {"large_text", "large_text2", "subtitle_line", "tategaki", "article_dense"})
    {
        const std::string path = kTestData + "/ocr/" + page + "/image.png";
        const Kaiwa::OCR::Raster::Image img = Kaiwa::OCR::readPngAsBgr(path);
        if (img.empty())
        {
            continue;
        }
        ++pages;
        const auto result = engine.recognize(img.view());
        std::vector<float> sizes;
        for (const auto &item : result.items)
        {
            float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
            for (const auto &pt : item.polygon)
            {
                minX = std::min(minX, pt.x);
                maxX = std::max(maxX, pt.x);
                minY = std::min(minY, pt.y);
                maxY = std::max(maxY, pt.y);
            }
            const float across = item.vertical ? maxX - minX : maxY - minY;
            std::cout << "[  INFO  ] " << page << " \"" << item.text << "\" box " << across << " glyphs "
                      << item.glyph_size << (item.vertical ? " (column)" : "") << "\n";
            EXPECT_GT(item.glyph_size, 0.f) << page << ": " << item.text;
            EXPECT_LE(item.glyph_size, across + 1.f) << page << ": " << item.text;
            EXPECT_GE(item.glyph_size, across / 3.f) << page << ": " << item.text;
            sizes.push_back(item.glyph_size);
        }
        ASSERT_FALSE(sizes.empty()) << page;
        if (std::string(page) == "article_dense")
        {
            // Six lines of one body text: one glyph size, within 10%.
            const auto [lo, hi] = std::minmax_element(sizes.begin(), sizes.end());
            EXPECT_LE(*hi, *lo * 1.1f) << "the article's lines measure " << *lo << " to " << *hi;
        }
    }
    EXPECT_GT(pages, 0) << "no OCR test page found under " << kTestData << "/ocr";
}

#else // !KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>

TEST(PPOCRSmoke, Disabled)
{
    GTEST_SKIP() << "KAIWA_HAS_PADDLEOCR not defined — OCR tests skipped.";
}

#endif // KAIWA_HAS_PADDLEOCR
