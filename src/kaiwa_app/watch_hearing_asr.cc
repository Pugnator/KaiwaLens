#include "watch_hearing.hh"

#ifdef KAIWA_HAS_ASR
#include <exception>
#include <future>

#include "kaiwa_asr/model_config.hh"
#endif

namespace KaiwaUI::WatchHearing
{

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
        auto recognizer = KaiwaAsr::Recognizer::create(config, options.threads, options.partialInterval);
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
