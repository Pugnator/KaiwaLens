/**
 * @file main.cc
 * @brief kaiwa_asr, the speech helper (spec 065, contracts/kaiwa-asr.md):
 *
 *   kaiwa_asr --model <folder> [--threads N] [--provider cpu|directml] file <wav>...
 *   kaiwa_asr --model <folder> [--threads N] stream --rate R
 *   kaiwa_asr --model <folder> check
 *
 * Exit codes: 0 success, 1 other, 2 usage, 3 model error, 4 audio error.
 */

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <deque>
#include <future>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <sherpa-onnx/c-api/c-api.h>

#include "lines.hh"
#include "model_config.hh"
#include "recognizer.hh"

namespace
{
using Clock = std::chrono::steady_clock;

constexpr int kExitOther = 1;
constexpr int kExitUsage = 2;
constexpr int kExitModel = 3;
constexpr int kExitAudio = 4;

// Audio that has waited unrecognised longer than this is skipped, so a line
// is never delivered minutes late (spec edge case). Waiting is measured per
// chunk, not by how much is queued: the pipe holds a couple of seconds the
// moment the model has loaded, and that is not lag. [H] until the bench.
constexpr double kBacklogSeconds = 2.0;

long millisecondsSince(Clock::time_point start)
{
    return static_cast<long>(std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - start).count());
}

/// Converts a rate to 16 kHz through the library's resampler.
class Resampler
{
  public:
    explicit Resampler(int rate) : rate_(rate)
    {
        if (rate_ != KaiwaAsr::kSampleRate)
        {
            const float cutoff = 0.99f * 0.5f * static_cast<float>(std::min(rate_, KaiwaAsr::kSampleRate));
            resampler_ = SherpaOnnxCreateLinearResampler(rate_, KaiwaAsr::kSampleRate, cutoff, 6);
        }
    }
    ~Resampler()
    {
        if (resampler_ != nullptr)
        {
            SherpaOnnxDestroyLinearResampler(resampler_);
        }
    }
    Resampler(const Resampler &) = delete;
    Resampler &operator=(const Resampler &) = delete;

    std::vector<float> operator()(const float *samples, std::size_t count, bool last)
    {
        if (resampler_ == nullptr)
        {
            return {samples, samples + count};
        }
        const SherpaOnnxResampleOut *out =
            SherpaOnnxLinearResamplerResample(resampler_, samples, static_cast<int32_t>(count), last ? 1 : 0);
        std::vector<float> result(out->samples, out->samples + out->n);
        SherpaOnnxLinearResamplerResampleFree(out);
        return result;
    }

  private:
    int rate_;
    const SherpaOnnxLinearResampler *resampler_ = nullptr;
};

struct Options
{
    std::string model;
    std::string command;
    std::vector<std::string> files;
    // One: beside the application a second thread only spins (measured on an
    // i7-7700, spec 066: a third of the processor for the same lines, the same
    // delay to within 0.04 s).
    int threads = 1;
    int rate = KaiwaAsr::kSampleRate;
    int delayMs = 0; // test hook: a recogniser that is slow, to prove the drop
    // The voice detector's settings, over what model.json says (0 = as given).
    float vadThreshold = 0.0f;
    float vadMinSilence = 0.0f;
    float vadMaxSpeech = 0.0f;
    // Audio that has waited longer than this is skipped; benchmarks that feed
    // a stream faster than real time raise it so nothing is.
    float backlogSeconds = static_cast<float>(kBacklogSeconds);
    // Unfinished lines while someone speaks: decode the speech so far this
    // often (seconds; 0 = never). Offline kinds only.
    float partialInterval = 0.0f;
    // Where the model runs: cpu, or directml on a DirectML runtime.
    std::string provider = "cpu";
};

bool parse(int argc, char **argv, Options &options)
{
    for (int i = 1; i < argc; ++i)
    {
        const std::string arg = argv[i];
        auto value = [&](std::string &into)
        {
            if (i + 1 >= argc)
            {
                return false;
            }
            into = argv[++i];
            return true;
        };
        std::string text;
        if (arg == "--model")
        {
            if (!value(options.model))
            {
                return false;
            }
        }
        else if (arg == "--provider")
        {
            // directml may carry sherpa-onnx's provider settings file:
            // directml:<file> (GraphOptimizationLevel=99, ...).
            if (!value(options.provider) || (options.provider != "cpu" && options.provider.rfind("directml", 0) != 0))
            {
                return false;
            }
        }
        else if (arg == "--partial-interval")
        {
            if (!value(text) || std::atof(text.c_str()) < 0.0)
            {
                return false;
            }
            options.partialInterval = static_cast<float>(std::atof(text.c_str()));
        }
        else if (arg == "--backlog-seconds")
        {
            if (!value(text) || std::atof(text.c_str()) <= 0.0)
            {
                return false;
            }
            options.backlogSeconds = static_cast<float>(std::atof(text.c_str()));
        }
        else if (arg == "--vad-threshold" || arg == "--vad-min-silence" || arg == "--vad-max-speech")
        {
            if (!value(text))
            {
                return false;
            }
            const float number = static_cast<float>(std::atof(text.c_str()));
            if (number <= 0.0f)
            {
                return false;
            }
            (arg == "--vad-threshold"     ? options.vadThreshold
             : arg == "--vad-min-silence" ? options.vadMinSilence
                                          : options.vadMaxSpeech) = number;
        }
        else if (arg == "--threads" || arg == "--rate" || arg == "--delay-ms")
        {
            if (!value(text))
            {
                return false;
            }
            const int number = std::atoi(text.c_str());
            if (number <= 0 && arg != "--delay-ms")
            {
                return false;
            }
            (arg == "--threads" ? options.threads : arg == "--rate" ? options.rate : options.delayMs) = number;
        }
        else if (options.command.empty())
        {
            options.command = arg;
        }
        else if (options.command == "file")
        {
            options.files.push_back(arg);
        }
        else
        {
            return false;
        }
    }
    const bool known = options.command == "file" || options.command == "stream" || options.command == "check";
    return known && !options.model.empty() && (options.command != "file" || !options.files.empty());
}

int runFiles(KaiwaAsr::Recognizer &recognizer, const Options &options)
{
    int status = 0;
    for (const auto &path : options.files)
    {
        const SherpaOnnxWave *wave = SherpaOnnxReadWave(path.c_str());
        if (wave == nullptr)
        {
            KaiwaAsr::writeError("audio.format", path + " is not a 16-bit PCM mono WAV");
            status = kExitAudio;
            continue;
        }
        Resampler resample(wave->sample_rate);
        const std::vector<float> samples = resample(wave->samples, static_cast<std::size_t>(wave->num_samples), true);
        const double duration = static_cast<double>(samples.size()) / KaiwaAsr::kSampleRate;
        SherpaOnnxFreeWave(wave);

        const auto start = Clock::now();
        std::string text;
        if (auto whole = recognizer.decodeWhole(samples.data(), samples.size()))
        {
            text = *whole;
        }
        else
        {
            std::vector<std::string> pieces;
            recognizer.setSink(
                [&](const KaiwaAsr::Line &line)
                {
                    if (line.final)
                    {
                        pieces.push_back(line.text);
                    }
                });
            recognizer.feed(samples.data(), samples.size());
            recognizer.flush();
            recognizer.setSink(nullptr);
            for (const auto &piece : pieces)
            {
                text += piece;
            }
        }
        KaiwaAsr::writeFile(path, duration, millisecondsSince(start), text);
    }
    return status;
}

/// Standard input is read on its own thread so that audio waiting for the
/// recogniser can be counted, and the oldest dropped, without any
/// operating-system call to ask a pipe how full it is.
int runStream(KaiwaAsr::Recognizer &recognizer, const Options &options)
{
    std::mutex mutex;
    std::condition_variable wake;
    struct Chunk
    {
        std::vector<float> samples; ///< at the input rate
        Clock::time_point arrived;
    };
    std::deque<Chunk> queue;
    bool ended = false;

    std::thread reader(
        [&]
        {
            const std::size_t chunk = static_cast<std::size_t>(options.rate / 10); // 100 ms
            std::vector<std::int16_t> raw(chunk);
            while (true)
            {
                const std::size_t got = std::fread(raw.data(), sizeof(std::int16_t), chunk, stdin);
                if (got == 0)
                {
                    break;
                }
                std::vector<float> floats(got);
                for (std::size_t i = 0; i < got; ++i)
                {
                    floats[i] = static_cast<float>(raw[i]) / 32768.0f;
                }
                {
                    const std::lock_guard<std::mutex> lock(mutex);
                    queue.push_back({std::move(floats), Clock::now()});
                }
                wake.notify_one();
            }
            {
                const std::lock_guard<std::mutex> lock(mutex);
                ended = true;
            }
            wake.notify_one();
        });

    recognizer.setSink([](const KaiwaAsr::Line &line) { KaiwaAsr::writeLine(line); });
    Resampler resample(options.rate);
    const auto limit =
        std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(options.backlogSeconds));

    while (true)
    {
        std::vector<float> chunk;
        std::size_t droppedSamples = 0;
        {
            std::unique_lock<std::mutex> lock(mutex);
            wake.wait(lock, [&] { return !queue.empty() || ended; });
            if (queue.empty())
            {
                break;
            }
            while (queue.size() > 1 && Clock::now() - queue.front().arrived > limit)
            {
                droppedSamples += queue.front().samples.size();
                queue.pop_front();
            }
            chunk = std::move(queue.front().samples);
            queue.pop_front();
        }
        if (droppedSamples > 0)
        {
            const double seconds = static_cast<double>(droppedSamples) / options.rate;
            recognizer.skip(static_cast<std::size_t>(seconds * KaiwaAsr::kSampleRate));
            KaiwaAsr::writeDropped(seconds);
        }
        const std::vector<float> converted = resample(chunk.data(), chunk.size(), false);
        recognizer.feed(converted.data(), converted.size());
        if (options.delayMs > 0)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(options.delayMs));
        }
    }
    reader.join();
    recognizer.flush();
    return 0;
}
} // namespace

int main(int argc, char **argv)
{
    KaiwaAsr::binaryStandardStreams();
    Options options;
    if (!parse(argc, argv, options))
    {
        std::cerr << "usage: kaiwa_asr --model <folder> [--threads N] [--provider cpu|directml] file <wav>...\n"
                     "       kaiwa_asr --model <folder> [--threads N] [--provider cpu|directml] stream --rate R\n"
                     "       kaiwa_asr --model <folder> check\n";
        return kExitUsage;
    }

    try
    {
        KaiwaAsr::ModelConfig config = KaiwaAsr::loadModelConfig(options.model);
        if (options.vadThreshold > 0.0f)
        {
            config.vad.threshold = options.vadThreshold;
        }
        if (options.vadMinSilence > 0.0f)
        {
            config.vad.minSilence = options.vadMinSilence;
        }
        if (options.vadMaxSpeech > 0.0f)
        {
            config.vad.maxSpeech = options.vadMaxSpeech;
        }
        const auto verifyStart = Clock::now();
        if (options.command == "check")
        {
            KaiwaAsr::verifyFiles(config);
            KaiwaAsr::writeReady(config.name, config.kindName(), 0, millisecondsSince(verifyStart), false);
            return 0;
        }
        // The files are checked while the model loads, not before it: each
        // takes seconds, and the learner waits for both. A file that fails
        // its check ends the start whatever the load did.
        auto verified = std::async(std::launch::async,
                                   [&]
                                   {
                                       KaiwaAsr::verifyFiles(config);
                                       return millisecondsSince(verifyStart);
                                   });
        const auto loadStart = Clock::now();
        const auto recognizer =
            KaiwaAsr::Recognizer::create(config, options.threads, options.partialInterval, options.provider);
        const long loadMs = millisecondsSince(loadStart);
        const long verifyMs = verified.get();
        KaiwaAsr::writeReady(config.name, config.kindName(), loadMs, verifyMs, true);

        return options.command == "file" ? runFiles(*recognizer, options) : runStream(*recognizer, options);
    }
    catch (const KaiwaAsr::ModelError &e)
    {
        KaiwaAsr::writeError(e.code(), e.what());
        return kExitModel;
    }
    catch (const std::exception &e)
    {
        KaiwaAsr::writeError("runtime", e.what());
        return kExitOther;
    }
}
