/**
 * @file tst_e2e_latency.cc
 * @brief End-to-end latency benchmark for the hotkey path (issue #272).
 *
 * Measures the stages a capture actually goes through — OCR inference,
 * tokenization for display, word analysis — on the real models and corpus,
 * and prints a per-stage breakdown with p50/p95 so the dominant term is
 * always visible.
 *
 * Budget (product target: "instant", ~150-200 ms perceptual):
 *   - OCR inference (warm):       target ≈ 150 ms, assert p95 < 2000 ms
 *   - tokenize (per OCR line):    target <   1 ms, assert p95 <  100 ms
 *   - analyze (per word):         target <   5 ms, assert p95 <  250 ms
 * Assertion ceilings are deliberately loose (CI machines vary); the printed
 * numbers are the real deliverable, the asserts catch order-of-magnitude
 * regressions.
 *
 * Skips when models / test image / dictionaries are unavailable.
 */

#include <gtest/gtest.h>

#include <opencv2/imgcodecs.hpp>

#include "ocr/paddleocr_engine.hpp"
#include "dict_search.hpp"
#include "dicts/dict_mgmt.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#include "nihongo/grammar/word_analyzer.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <string>
#include <vector>

namespace
{
  const std::string kModelDir = PPOCR_MODEL_DIR;
  const std::string kDataDir = OCR_TEST_DATA_DIR;
  const std::string kDetModel = kModelDir + "/det.onnx";
  const std::string kRecModel = kModelDir + "/rec.onnx";
  const std::string kDict = kModelDir + "/japan_dict.txt";
  const std::string kTestImage = kDataDir + "/ocr_test.png";

  struct StageStats
  {
    double p50 = 0.0;
    double p95 = 0.0;
    double mean = 0.0;
  };

  StageStats stats(std::vector<double> samples)
  {
    StageStats out;
    if (samples.empty())
    {
      return out;
    }
    std::sort(samples.begin(), samples.end());
    out.p50 = samples[samples.size() / 2];
    out.p95 = samples[static_cast<size_t>(0.95 * static_cast<double>(samples.size() - 1))];
    double sum = 0.0;
    for (double v : samples)
    {
      sum += v;
    }
    out.mean = sum / static_cast<double>(samples.size());
    return out;
  }

  template <typename Fn>
  std::vector<double> timeIterations(int iterations, Fn &&fn)
  {
    std::vector<double> samples;
    samples.reserve(static_cast<size_t>(iterations));
    for (int i = 0; i < iterations; ++i)
    {
      const auto t0 = std::chrono::steady_clock::now();
      fn();
      const auto t1 = std::chrono::steady_clock::now();
      samples.push_back(std::chrono::duration<double, std::milli>(t1 - t0).count());
    }
    return samples;
  }

  void printStage(const char *name, const StageStats &s, const char *unitNote)
  {
    printf("[e2e] %-26s p50=%8.2f ms  p95=%8.2f ms  mean=%8.2f ms  %s\n",
           name, s.p50, s.p95, s.mean, unitNote);
  }

  TEST(E2ELatency, HotkeyPathBudget)
  {
    if (!std::ifstream(kDetModel).good() || !std::ifstream(kTestImage).good())
    {
      GTEST_SKIP() << "Models or test image unavailable";
    }
    if (DictManagement::isJmDictEmpty())
    {
      GTEST_SKIP() << "JMdict not populated";
    }

    cv::Mat img = cv::imread(kTestImage, cv::IMREAD_COLOR);
    ASSERT_FALSE(img.empty());

    // ── Stage 0: engine warm-up (reported once, not part of steady state) ──
    Kaiwa::OCR::PaddleOCRConfig cfg;
    cfg.det_model_path = kDetModel;
    cfg.rec_model_path = kRecModel;
    cfg.dict_path = kDict;
    cfg.cpu_threads = 4;

    Kaiwa::OCR::PaddleOCREngine engine(cfg);
    const auto warm = timeIterations(1, [&] { ASSERT_TRUE(engine.init()); });
    printf("[e2e] %-26s %.0f ms (one-time, off the hotkey path since #279)\n",
           "model warm-up", warm[0]);

    // ── Stage 1: OCR inference, warm ───────────────────────────────────────
    Kaiwa::OCR::OCREngineResult ocrResult;
    (void)engine.recognize(img); // first-run allocation noise out of the way
    const auto ocrStats = stats(timeIterations(15, [&]
                                               { ocrResult = engine.recognize(img); }));
    ASSERT_FALSE(ocrResult.items.empty());

    // ── Stage 2: tokenization of every recognized line ─────────────────────
    Search::DictSearch::Ptr search = Search::DictSearch::sharedInstance();
    Tokenizer::JMDictTokenizerDict dict(search->jmdict.get());
    Tokenizer::Options opts;
    opts.frequency_weighted = true;
    Tokenizer::MaxMatchTokenizer tokenizer(dict, opts);

    std::vector<Tokenizer::Token> tokens;
    tokens = tokenizer.tokenize(ocrResult.items[0].text); // surface-index warm-up
    const auto tokStats = stats(timeIterations(50, [&]
                                               {
                                                 for (const auto &item : ocrResult.items)
                                                 {
                                                   tokens = tokenizer.tokenize(item.text);
                                                 }
                                               }));

    // ── Stage 3: word analysis of the first known token ────────────────────
    std::string word;
    for (const auto &item : ocrResult.items)
    {
      for (const auto &token : tokenizer.tokenize(item.text))
      {
        if (token.known && token.text.size() > 3)
        {
          word = token.text;
          break;
        }
      }
      if (!word.empty())
      {
        break;
      }
    }
    ASSERT_FALSE(word.empty()) << "No known token in OCR output";

    Grammar::WordAnalyzer analyzer;
    (void)analyzer.analyze(word); // warm caches
    const auto anaStats = stats(timeIterations(20, [&]
                                               { (void)analyzer.analyze(word); }));

    // ── Report ─────────────────────────────────────────────────────────────
    printf("[e2e] hotkey-path stage breakdown (%zu OCR items, word '%s'):\n",
           ocrResult.items.size(), word.c_str());
    printStage("OCR inference (warm)", ocrStats, "");
    printStage("tokenize (all lines)", tokStats, "");
    printStage("analyze (one word)", anaStats, "");
    printf("[e2e] composed capture->popup p50: %.1f ms (+ capture/BitBlt, window creation)\n",
           ocrStats.p50 + tokStats.p50);
    printf("[e2e] composed word lookup   p50: %.1f ms (+ UI dwell)\n", anaStats.p50);

    // ── Order-of-magnitude regression gates ────────────────────────────────
    EXPECT_LT(ocrStats.p95, 2000.0) << "OCR inference regressed";
    EXPECT_LT(tokStats.p95, 100.0) << "Tokenization regressed";
    EXPECT_LT(anaStats.p95, 250.0) << "Word analysis regressed";
  }
} // anonymous namespace
