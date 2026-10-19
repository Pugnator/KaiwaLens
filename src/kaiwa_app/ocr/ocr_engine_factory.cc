/// @file ocr_engine_factory.cc
/// @brief OCR engine factory implementation.

#include "ocr_engine_factory.hh"
#include "settings/manager.hh"
#include "ocr/ocr_log.hh"
#include <cstdint>

#ifdef KAIWA_HAS_PADDLEOCR
#include "paddleocr_engine.hh"

#include <algorithm>
#include <thread>
#endif

namespace Kaiwa::OCR
{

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
        PaddleOCRConfig cfg;
        // A downloaded model wins over the shipped one; a package keeps the
        // two apart (spec 026 T031). Unchanged paths on Windows.
        cfg.det_model_path =
            Settings::resolveShippedFile(settings.getString("ocr.paddleocr.det_model", "models/ppocr/det.onnx"));
        cfg.rec_model_path =
            Settings::resolveShippedFile(settings.getString("ocr.paddleocr.rec_model", "models/ppocr/rec.onnx"));
        cfg.dict_path =
            Settings::resolveShippedFile(settings.getString("ocr.paddleocr.rec_dict", "models/ppocr/japan_dict.txt"));
        cfg.use_gpu = settings.getBool("ocr.paddleocr.use_gpu", false);
        cfg.execution_provider = settings.getString("ocr.paddleocr.execution_provider",
                                                     cfg.use_gpu ? "directml" : "cpu");
        // Physical cores, not logical, and not a fixed 4 (#380).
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
        cfg.max_side = settings.getInt("ocr.paddleocr.max_side", 320);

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

} // namespace Kaiwa::OCR
