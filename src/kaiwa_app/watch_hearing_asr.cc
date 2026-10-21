#include "watch_hearing.hh"

#ifdef KAIWA_HAS_ASR
#include <algorithm>
#include <exception>
#include <future>

#include "kaiwa_asr/model_config.hh"
#include "logger/log.hpp"
#if defined(_WIN32) && defined(KAIWA_HAS_PADDLEOCR)
#include <onnxruntime_cxx_api.h>
#endif
#endif

namespace KaiwaUI::WatchHearing
{

bool runtimeHasDirectML()
{
#if defined(KAIWA_HAS_ASR) && defined(_WIN32) && defined(KAIWA_HAS_PADDLEOCR)
    // The application's own onnxruntime.dll, the one Hear's sherpa-onnx runs
    // on; it does not change while the application runs.
    static const bool has = []
    {
        const auto available = Ort::GetAvailableProviders();
        return std::find(available.begin(), available.end(), "DmlExecutionProvider") != available.end();
    }();
    return has;
#else
    return false;
#endif
}

std::unique_ptr<KaiwaAsr::Recognizer> realRecognizer(const Options &options, std::string &error)
{
#ifdef KAIWA_HAS_ASR
    try
    {
        KaiwaAsr::ModelConfig config = KaiwaAsr::loadModelConfig(options.modelDir);
        if (options.vadThreshold > 0.0f)
        {
            config.vad.threshold = options.vadThreshold;
        }
        if (options.vadMinSilence > 0.0f)
        {
            config.vad.minSilence = options.vadMinSilence;
        }
        // The files are checked while the model loads, not before it: each
        // takes seconds, and the learner waits for both. A file that fails its
        // check ends the start whatever the load did.
        auto verified = std::async(std::launch::async, [&config] { KaiwaAsr::verifyFiles(config); });
        LOG_INFO("Hearing: {} on {}\n", config.name, options.provider);
        auto recognizer =
            KaiwaAsr::Recognizer::create(config, options.threads, options.partialInterval, options.provider);
        verified.get();
        return recognizer;
    }
    catch (const std::exception &e)
    {
        error = e.what();
    }
    return nullptr;
#else
    (void)options;
    error = "this build has no speech recognizer";
    return nullptr;
#endif
}

} // namespace KaiwaUI::WatchHearing
