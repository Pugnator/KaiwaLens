/// @file ocr_engine_factory.cc
/// @brief OCR engine factory implementation.

#include "ocr_engine_factory.hh"
#include "settings/manager.hh"
#include "ocr/ocr_log.hh"
#include <cstdint>
#include <chrono>

#ifdef KAIWA_HAS_PADDLEOCR
#include "paddleocr_engine.hh"

#include <algorithm>
#include <thread>
#endif

namespace Kaiwa::OCR
{

#ifdef KAIWA_HAS_PADDLEOCR
PaddleOCRConfig paddleConfig(const Settings::SettingsManager &settings)
{
    PaddleOCRConfig cfg;
    // A downloaded model wins over the shipped one; a package keeps the
    // two apart (spec 026 T031). Unchanged paths on Windows.
    cfg.det_model_path =
        Settings::resolveShippedFile(settings.getString("ocr.paddleocr.det_model", "models/ppocr/det.onnx"));
    cfg.rec_model_path =
        Settings::resolveShippedFile(settings.getString("ocr.paddleocr.rec_model", "models/ppocr/rec.onnx"));
    cfg.dict_path =
        Settings::resolveShippedFile(settings.getString("ocr.paddleocr.rec_dict", "models/ppocr/japan_dict.txt"));
    cfg.execution_provider = settings.getString("ocr.paddleocr.execution_provider", "auto");
    // Respect the configured count (the shipped setting is 4). Only a
    // missing key uses the physical-core estimate below (#380).
    //
    // Measured with kaiwa_bench on an i7-7700 (4 physical / 8 logical),
    // OCR p50 on the subtitle case: 1 thread 169 ms, 2 threads 116 ms,
    // 4 threads 106 ms, 6 threads 169 ms, 8 threads 263 ms. Past the
    // physical core count it gets WORSE - 8 threads is 2.5x slower than
    // 4 - because the inference threads fight over the same execution
    // units. The old fixed 4 was right on this machine by luck and would
    // oversubscribe a dual-core one just as badly.
    //
    // hardware_concurrency() reports logical processors, so halving it is
    // the usual estimate for physical cores. An explicit setting still
    // wins: this only changes what happens when nobody chose.
    const uint32_t logical = std::max(1u, std::thread::hardware_concurrency());
    const int32_t physicalGuess = static_cast<int32_t>(std::max(1u, logical / 2u));
    cfg.cpu_threads = settings.getInt("ocr.paddleocr.cpu_threads", physicalGuess);
    cfg.allow_spinning = settings.getBool("ocr.paddleocr.allow_spinning", false);
    cfg.precision = settings.getString("ocr.paddleocr.precision", "fp32");
    cfg.det_thresh = settings.getFloat("ocr.det_threshold", 0.3f);
    cfg.rec_thresh = settings.getFloat("ocr.rec_threshold", 0.3f);
    cfg.max_side = settings.getInt("ocr.paddleocr.max_side", 960);
    // The old shipped 320 was silently clamped to 480. Restore the page
    // default for that obsolete value; keep explicit supported choices.
    if (cfg.max_side < 480)
    {
        cfg.max_side = 960;
    }

    return cfg;
}
#endif

std::unique_ptr<IOCREngine> createEngine(const std::string &engineName, const Settings::SettingsManager &settings)
{
    if (engineName == "none")
    {
        LOG_INFO("OCR engine disabled by settings\n");
        return nullptr;
    }

    if (engineName == "paddleocr")
    {
#ifdef KAIWA_HAS_PADDLEOCR
        const PaddleOCRConfig cfg = paddleConfig(settings);

        auto engine = std::make_unique<PaddleOCREngine>(cfg);
        LOG_INFO("Created PaddleOCR engine (ONNX Runtime, {} threads, spinning {})\n", cfg.cpu_threads,
                 cfg.allow_spinning);
        return engine;
#else
        // There used to be a fall-through to an HTTP engine here. It was
        // removed because it could not return text: its result path was an
        // unimplemented TODO from the day it was written, so every capture
        // came back empty. Saying OCR is unavailable is the same outcome
        // stated honestly.
        LOG_WARN("PaddleOCR requested but this build has no OCR engine; OCR is unavailable\n");
        return nullptr;
#endif
    }

    if (engineName == "http")
    {
        LOG_ERROR("ocr.engine is 'http', and the HTTP engine was removed - it never returned any text. "
                  "Set ocr.engine to 'paddleocr'\n");
        return nullptr;
    }

    LOG_ERROR("Unknown OCR engine: '{}' — disabling OCR\n", engineName);
    return nullptr;
}

std::unique_ptr<IOCREngine> createEngine(const Settings::SettingsManager &settings)
{
    std::string engineName = settings.getString("ocr.engine", "paddleocr");
    return createEngine(engineName, settings);
}

/// One throwaway inference, so the user's first capture is not the one that
/// pays for it.
///
/// Loading a model is not running one: ONNX Runtime allocates its arenas and
/// completes graph setup on the first Run(), which is measurable enough that
/// tst_e2e_latency discards a recognize() before it starts timing. The image
/// carries drawn glyphs rather than being blank, because a blank frame gives
/// detection nothing to find and the recognition model would never run.
void warmUpEngine(Kaiwa::OCR::IOCREngine &engine)
{
#ifdef KAIWA_HAS_PADDLEOCR
    const auto started = std::chrono::steady_clock::now();
    // Bars rather than letters (spec 019). This canvas exists to make the
    // engine allocate its tensors and touch its weights once, before a
    // user is waiting; what is drawn on it is never read back. cv::putText
    // was the last thing in the tree pulling in a font renderer for four
    // characters nobody sees.
    Raster::Image canvas(320, 96, 3);
    std::fill(canvas.px.begin(), canvas.px.end(), uint8_t{255});
    for (int32_t i = 0; i < 4; ++i)
    {
        const int32_t x = 16 + i * 72;
        for (int32_t y = 20; y < 76; ++y)
        {
            uint8_t *row = canvas.row(y);
            for (int32_t w = 0; w < 24; ++w)
            {
                const int32_t px = x + w;
                row[px * 3 + 0] = 0;
                row[px * 3 + 1] = 0;
                row[px * 3 + 2] = 0;
            }
        }
    }
    const auto result = engine.recognize(canvas.view());
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    // Logged, not asserted: what matters is that the cost was paid here. An
    // empty result is fine - the first Run() happened either way.
    LOG_INFO("OCRManager: warm-up inference {} ms, {} region(s)\n", ms, result.items.size());
#else
    (void)engine;
#endif
}

} // namespace Kaiwa::OCR
