#include "recognizer.hh"
#include "decode_lane.hh"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <nlohmann/json.hpp>
#include <sherpa-onnx/c-api/c-api.h>

namespace KaiwaAsr
{
namespace
{
using Clock = std::chrono::steady_clock;
// An offline model is not asked for more than this at once (SenseVoice and
// the transducers are trained on clips of about this length).
constexpr double kWholeLimitSeconds = 30.0;

// A segment the voice detector cut is padded with this much silence on each
// side before it is decoded. Handed over cropped to the speech, the models
// mis-hear it ("彼女は先生です" came back as "はい"): they are trained on
// utterances with silence around them. [H] length.
constexpr double kSegmentPaddingSeconds = 0.3;

// The unfinished line decodes the run of talk from where it began, so each
// one grows from the same start and two agree. The detector's pauses make the
// final lines. A run it does not cut (a monologue, a song) is cut by the
// recogniser once it is kCommitAfterSeconds long, at its longest gap of at
// least kGapSeconds no earlier than kCutEarliestSeconds into it, and at its
// longest quiet stretch there whatever its length once it reaches
// kHardCapSeconds. What came before the cut becomes a final line and the
// unfinished line goes on from it.
//
// Why: the unfinished line used to decode the newest 6 s, sliding along with
// the talk, so it began somewhere else each time; no two agreed, and nothing
// was shown until the detector's final line, 20 s of it at once (the owner's
// trial, 2026-10-21). Why so seldom: every cut risks a phrase. A clip that
// begins inside a phrase loses the whole phrase (reazonspeech-k2-v2 on the
// gameplay commentary: a cut 60 ms into a stop dropped "応援アイテムもゲット
// できます", one in the silence of a small っ, as long as many pauses between
// phrases, dropped "できるみたいで"), and cuts every 5-10 s lost a phrase in
// most of them, where the detector's 20 s lines lost none. The cost: on two
// threads a 10 s clip decodes in about 0.4 s and 15-20 s in 1-1.6 s, and the
// next unfinished line waits twice that. [H] lengths.
constexpr double kCommitAfterSeconds = 20.0;
constexpr double kHardCapSeconds = 25.0;
constexpr double kCutEarliestSeconds = 12.0;
constexpr double kGapSeconds = 0.1;
// A gap is frames this long whose level is below kGapLevel times the median
// frame level of the run of talk; one closer than kGapMarginSeconds to either
// end is not taken (the start was cut already; at the end, speech may not
// have resumed).
constexpr double kGapFrameSeconds = 0.02;
constexpr double kGapLevel = 0.2;
constexpr double kGapMarginSeconds = 1.0;
// The detector flags speech a little after it began; the unfinished line starts
// this far before the flag.
constexpr double kPartialLookbackSeconds = 0.5;
// Audio kept for the unfinished line. It is trimmed back to this once it has
// grown by kRecentSlackSeconds, so the oldest audio is cut off in one piece now
// and then and not on every 100 ms chunk (the whole buffer was moved each time).
// More than kHardCapSeconds, so a run is never decoded from anywhere but its
// start.
constexpr double kRecentSeconds = kWholeLimitSeconds;
constexpr double kRecentSlackSeconds = 2.0;
// The next unfinished line waits at least this many times as long as the last
// took to decode: a slow machine, or a long sentence, is not asked for more
// work than it can do beside the rest of the program. On the GPU the decode
// leaves the CPU mostly free, so the wait is only as long as the decode.
constexpr double kPartialBackoff = 2.0;
constexpr double kGpuPartialBackoff = 1.0;

// On the GPU (DirectML) every clip is padded with silence up to a whole number
// of these: DirectML prepares the encoder once for each input length it meets,
// about a second, and a length it has met runs fast (an 8 s clip in 136 ms
// against 400 ms on the CPU; 20 s in 650 ms against 1000). Unpadded, each
// unfinished line was a new length and the GPU was slower than the CPU
// (GTX 1650 SUPER, 2026-10-21). A clip of up to kWholeLimitSeconds meets at
// most 15 lengths.
constexpr double kGpuLengthStepSeconds = 2.0;

// Silence appended to a streaming model's input when it ends: long enough for
// its widest chunk and look-ahead.
constexpr double kTailPaddingSeconds = 1.0;

std::string textOf(const char *json)
{
    if (json == nullptr)
    {
        return {};
    }
    const auto parsed = nlohmann::json::parse(json, nullptr, false);
    if (parsed.is_discarded())
    {
        return {};
    }
    return parsed.value("text", std::string());
}

std::string trimmed(std::string text)
{
    const auto first = text.find_first_not_of(" \t\r\n");
    if (first == std::string::npos)
    {
        return {};
    }
    text.erase(0, first);
    text.erase(text.find_last_not_of(" \t\r\n") + 1);
    return text;
}

class OfflineRecognizer final : public Recognizer
{
  public:
    OfflineRecognizer(const ModelConfig &config, int threads, double partialInterval, const std::string &provider)
        : gpu_(provider.rfind("directml", 0) == 0), partialInterval_(partialInterval)
    {
        // The strings the C struct points at must outlive the call.
        const std::string tokens = config.path("tokens");
        std::string encoder, decoder, joiner, model, language;
        SherpaOnnxOfflineRecognizerConfig rc;
        std::memset(&rc, 0, sizeof(rc));
        rc.feat_config.sample_rate = kSampleRate;
        rc.feat_config.feature_dim = 80;
        rc.decoding_method = "greedy_search";
        rc.model_config.tokens = tokens.c_str();
        rc.model_config.num_threads = threads;
        rc.model_config.provider = provider.c_str();
        switch (config.kind)
        {
        case Kind::OfflineTransducer:
            encoder = config.path("encoder");
            decoder = config.path("decoder");
            joiner = config.path("joiner");
            rc.model_config.transducer.encoder = encoder.c_str();
            rc.model_config.transducer.decoder = decoder.c_str();
            rc.model_config.transducer.joiner = joiner.c_str();
            break;
        case Kind::OfflineSenseVoice:
            model = config.path("model");
            language = config.options.value("language", std::string("auto"));
            rc.model_config.sense_voice.model = model.c_str();
            rc.model_config.sense_voice.language = language.c_str();
            rc.model_config.sense_voice.use_itn = config.options.value("use_itn", false) ? 1 : 0;
            break;
        case Kind::OfflineNemoCtc:
            model = config.path("model");
            rc.model_config.nemo_ctc.model = model.c_str();
            break;
        default:
            throw ModelError("model.config", "not an offline kind");
        }
        recognizer_ = SherpaOnnxCreateOfflineRecognizer(&rc);
        if (recognizer_ == nullptr)
        {
            throw ModelError("runtime", "the library refused to load " + config.name);
        }

        const std::string vadModel = config.path("vad");
        SherpaOnnxVadModelConfig vc;
        std::memset(&vc, 0, sizeof(vc));
        vc.silero_vad.model = vadModel.c_str();
        vc.silero_vad.threshold = config.vad.threshold;
        vc.silero_vad.min_silence_duration = config.vad.minSilence;
        vc.silero_vad.min_speech_duration = 0.25f;
        vc.silero_vad.window_size = 512;
        vc.silero_vad.max_speech_duration = config.vad.maxSpeech;
        vc.sample_rate = kSampleRate;
        vc.num_threads = 1;
        vc.provider = "cpu";
        vad_ = SherpaOnnxCreateVoiceActivityDetector(&vc, 60.0f);
        if (vad_ == nullptr)
        {
            SherpaOnnxDestroyOfflineRecognizer(recognizer_);
            throw ModelError("runtime", "the library refused to load the voice activity model");
        }
        if (partialInterval_ > 0.0)
        {
            worker_ = std::thread([this] { partialWorker(); });
        }
    }

    ~OfflineRecognizer() override
    {
        endUnfinished();
        if (worker_.joinable())
        {
            {
                const std::lock_guard<std::mutex> lock(jobMutex_);
                stopping_ = true;
            }
            jobReady_.notify_one();
            worker_.join();
        }
        SherpaOnnxDestroyVoiceActivityDetector(vad_);
        SherpaOnnxDestroyOfflineRecognizer(recognizer_);
    }

    void feed(const float *samples, std::size_t count) override
    {
        SherpaOnnxVoiceActivityDetectorAcceptWaveform(vad_, samples, static_cast<int32_t>(count));
        fed_ += count;
        receivedAt_.store(clock());
        if (partialInterval_ > 0.0)
        {
            keep(samples, count);
        }
        drain();
        if (partialInterval_ > 0.0)
        {
            partial();
        }
    }

    void flush() override
    {
        SherpaOnnxVoiceActivityDetectorFlush(vad_);
        drain();
    }

    void skip(std::size_t count) override
    {
        flush();
        SherpaOnnxVoiceActivityDetectorReset(vad_);
        base_ += fed_ + count;
        fed_ = 0;
        receivedAt_.store(clock());
        recent_.clear();
        recentBase_ = base_;
        inSpeech_ = false;
        endUnfinished();
    }

    std::optional<std::string> decodeWhole(const float *samples, std::size_t count) override
    {
        if (static_cast<double>(count) / kSampleRate > kWholeLimitSeconds)
        {
            return std::nullopt;
        }
        endUnfinished();
        return decode(samples, count);
    }

  private:
    /// The clock, in samples: everything fed, dropped audio included.
    std::size_t clock() const
    {
        return base_ + fed_;
    }

    /// Remember the most recent audio for the unfinished line.
    void keep(const float *samples, std::size_t count)
    {
        recent_.insert(recent_.end(), samples, samples + count);
        const std::size_t limit = static_cast<std::size_t>(kRecentSeconds * kSampleRate);
        if (recent_.size() > limit + static_cast<std::size_t>(kRecentSlackSeconds * kSampleRate))
        {
            const std::size_t drop = recent_.size() - limit;
            recent_.erase(recent_.begin(), recent_.begin() + static_cast<std::ptrdiff_t>(drop));
            recentBase_ += drop;
        }
    }

    /// While someone is speaking, the speech so far, decoded now and then.
    void partial()
    {
        if (SherpaOnnxVoiceActivityDetectorDetected(vad_) == 0)
        {
            inSpeech_ = false;
            return;
        }
        const std::size_t now = clock();
        const std::size_t interval = static_cast<std::size_t>(partialInterval_ * kSampleRate);
        if (!inSpeech_)
        {
            inSpeech_ = true;
            const std::size_t lookback = static_cast<std::size_t>(kPartialLookbackSeconds * kSampleRate);
            speechStart_ = std::max(now > lookback ? now - lookback : 0, finalEnd_);
            nextPartial_ = now + interval;
            return;
        }
        if (now < nextPartial_)
        {
            return;
        }
        // The wait is the interval, or longer when the last decode was slow.
        const double lastDecode = lastDecodeSeconds_.load(std::memory_order_relaxed);
        const double backoff = gpu_ ? kGpuPartialBackoff : kPartialBackoff;
        nextPartial_ = now + std::max(interval, static_cast<std::size_t>(backoff * lastDecode * kSampleRate));
        std::size_t from = std::max({speechStart_, finalEnd_, recentBase_});
        if (const auto cut = cutAt(from, now))
        {
            from = commitThrough(*cut, from);
        }
        if (from >= now)
        {
            return;
        }
        const std::size_t pad = static_cast<std::size_t>(kSegmentPaddingSeconds * kSampleRate);
        std::vector<float> padded(pad + (now - from) + pad, 0.0f);
        std::copy(recent_.begin() + static_cast<std::ptrdiff_t>(from - recentBase_), recent_.end(),
                  padded.begin() + static_cast<std::ptrdiff_t>(pad));
        // Decoded on the worker, so that the detector and the final lines are
        // not held up by it; a job still waiting is replaced by this newer one.
        {
            const std::lock_guard<std::mutex> lock(jobMutex_);
            job_ = Job{std::move(padded), from, now, decodeLane_.generation(), Clock::now()};
            hasJob_ = true;
        }
        jobReady_.notify_one();
    }

    /// Where to cut the run of talk from @p from to @p now (both inside
    /// recent_), or nothing yet: the middle of its longest gap between
    /// phrases once it is long enough, or of its longest quiet stretch at the
    /// cap.
    std::optional<std::size_t> cutAt(std::size_t from, std::size_t now) const
    {
        const auto samples = [](double seconds) { return static_cast<std::size_t>(seconds * kSampleRate); };
        if (now <= from || now - from < samples(kCommitAfterSeconds))
        {
            return std::nullopt;
        }
        const std::size_t frame = samples(kGapFrameSeconds);
        std::vector<double> level;
        level.reserve((now - from) / frame);
        for (std::size_t at = from; at + frame <= now; at += frame)
        {
            double energy = 0.0;
            for (std::size_t i = at; i < at + frame; ++i)
            {
                const double sample = recent_[i - recentBase_];
                energy += sample * sample;
            }
            level.push_back(energy);
        }
        std::vector<double> sorted = level;
        std::nth_element(sorted.begin(), sorted.begin() + static_cast<std::ptrdiff_t>(sorted.size() / 2), sorted.end());
        // Energy, so the level ratio is squared.
        const double quiet = sorted[sorted.size() / 2] * kGapLevel * kGapLevel;
        const std::size_t margin = samples(kGapMarginSeconds) / frame;
        const std::size_t gapFrames = std::max<std::size_t>(1, samples(kGapSeconds) / frame);
        std::size_t longestStart = 0;
        std::size_t longest = 0;
        std::size_t runStart = 0;
        std::size_t run = 0;
        const std::size_t earliest = std::max(margin, samples(kCutEarliestSeconds) / frame);
        for (std::size_t k = earliest; k + margin < level.size(); ++k)
        {
            if (level[k] < quiet)
            {
                runStart = run == 0 ? k : runStart;
                ++run;
                continue;
            }
            if (run > longest)
            {
                longest = run;
                longestStart = runStart;
            }
            run = 0;
        }
        if (longest < gapFrames && now - from < samples(kHardCapSeconds))
        {
            return std::nullopt;
        }
        if (longest == 0)
        {
            // Not one quiet frame where a cut may go: the quietest one, then.
            const auto least = std::min_element(level.begin() + static_cast<std::ptrdiff_t>(earliest),
                                                level.end() - static_cast<std::ptrdiff_t>(margin));
            return from + static_cast<std::size_t>(least - level.begin()) * frame + frame / 2;
        }
        return from + (longestStart * frame) + (longest * frame) / 2;
    }

    /// Makes the speech from @p from to @p cut a final line, decoded now,
    /// and returns where the unfinished line goes on from (@p cut). The
    /// detector's own final line for this speech later starts at @p cut
    /// (drain()).
    std::size_t commitThrough(std::size_t cut, std::size_t from)
    {
        const auto queued = Clock::now();
        Clock::time_point started;
        endUnfinished();
        const std::size_t pad = static_cast<std::size_t>(kSegmentPaddingSeconds * kSampleRate);
        std::vector<float> padded(pad + (cut - from) + pad, 0.0f);
        std::copy(recent_.begin() + static_cast<std::ptrdiff_t>(from - recentBase_),
                  recent_.begin() + static_cast<std::ptrdiff_t>(cut - recentBase_),
                  padded.begin() + static_cast<std::ptrdiff_t>(pad));
        const std::string text = decode(padded.data(), padded.size(), {}, &started);
        finalEnd_ = cut;
        speechStart_ = cut;
        const std::lock_guard<std::mutex> lock(emitMutex_);
        if (!text.empty())
        {
            emit({static_cast<double>(from) / kSampleRate, static_cast<double>(cut) / kSampleRate, text, true,
                  static_cast<double>(clock()) / kSampleRate, queued, started});
        }
        return cut;
    }

    /// The unfinished-line thread: decodes the newest window, and says it only
    /// if no final line has been emitted since the window was cut.
    void partialWorker()
    {
        while (true)
        {
            Job job;
            {
                std::unique_lock<std::mutex> lock(jobMutex_);
                jobReady_.wait(lock, [&] { return hasJob_ || stopping_; });
                if (stopping_)
                {
                    return;
                }
                job = std::move(job_);
                hasJob_ = false;
            }
            Clock::time_point started;
            const std::string text = decode(job.samples.data(), job.samples.size(), job.generation, &started);
            const std::lock_guard<std::mutex> lock(emitMutex_);
            if (job.generation != decodeLane_.generation())
            {
                continue;
            }
            lastDecodeSeconds_ = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
            if (!text.empty() && text != lastPartial_)
            {
                lastPartial_ = text;
                emit({static_cast<double>(job.from) / kSampleRate, static_cast<double>(job.now) / kSampleRate, text,
                      false, static_cast<double>(receivedAt_.load()) / kSampleRate, job.queuedAt, started});
            }
        }
    }

    /// A final line or a skip ends the unfinished one: what the worker is
    /// still decoding is out of date and is not said.
    void endUnfinished()
    {
        const std::lock_guard<std::mutex> lock(emitMutex_);
        decodeLane_.invalidate();
        lastPartial_.clear();
        const std::lock_guard<std::mutex> jobLock(jobMutex_);
        hasJob_ = false;
    }

    std::string decode(const float *samples, std::size_t count, std::optional<uint64_t> generation = {},
                       Clock::time_point *started = nullptr)
    {
        auto turn = decodeLane_.enter(generation);
        if (!turn.owns_lock())
        {
            return {}; // a final overtook this partial while it waited
        }
        if (started)
        {
            *started = Clock::now();
        }
        std::vector<float> stepped;
        if (gpu_)
        {
            const std::size_t step = static_cast<std::size_t>(kGpuLengthStepSeconds * kSampleRate);
            stepped.assign(samples, samples + count);
            stepped.resize((count + step - 1) / step * step, 0.0f);
            samples = stepped.data();
            count = stepped.size();
        }
        const SherpaOnnxOfflineStream *stream = SherpaOnnxCreateOfflineStream(recognizer_);
        SherpaOnnxAcceptWaveformOffline(stream, kSampleRate, samples, static_cast<int32_t>(count));
        SherpaOnnxDecodeOfflineStream(recognizer_, stream);
        const char *json = SherpaOnnxGetOfflineStreamResultAsJson(stream);
        std::string text = trimmed(textOf(json));
        SherpaOnnxDestroyOfflineStreamResultJson(json);
        SherpaOnnxDestroyOfflineStream(stream);
        return text;
    }

    void drain()
    {
        while (SherpaOnnxVoiceActivityDetectorEmpty(vad_) == 0)
        {
            const auto queued = Clock::now();
            Clock::time_point started;
            endUnfinished(); // invalidate pending partials before waiting for the model
            const SherpaOnnxSpeechSegment *segment = SherpaOnnxVoiceActivityDetectorFront(vad_);
            const std::size_t start = base_ + static_cast<std::size_t>(segment->start);
            const std::size_t whole = static_cast<std::size_t>(segment->n);
            // What a cut in a long run already said is not said again.
            const std::size_t said = finalEnd_ > start ? std::min(finalEnd_ - start, whole) : 0;
            const std::size_t count = whole - said;
            const double t0 = static_cast<double>(start + said) / kSampleRate;
            const std::size_t pad = static_cast<std::size_t>(kSegmentPaddingSeconds * kSampleRate);
            std::vector<float> padded(pad + count + pad, 0.0f);
            std::copy(segment->samples + said, segment->samples + whole,
                      padded.begin() + static_cast<std::ptrdiff_t>(pad));
            // A few samples left after a cut are not decoded: the models make
            // words out of nothing.
            const std::string text = count >= static_cast<std::size_t>(kSegmentPaddingSeconds * kSampleRate)
                                         ? decode(padded.data(), padded.size(), {}, &started)
                                         : std::string();
            finalEnd_ = std::max(finalEnd_, start + whole);
            SherpaOnnxDestroySpeechSegment(segment);
            SherpaOnnxVoiceActivityDetectorPop(vad_);
            {
                // Under the emit lock, so no unfinished line of this segment
                // can follow its final one.
                const std::lock_guard<std::mutex> lock(emitMutex_);
                if (!text.empty())
                {
                    emit({t0, t0 + static_cast<double>(count) / kSampleRate, text, true,
                          static_cast<double>(base_ + fed_) / kSampleRate, queued, started});
                }
            }
        }
    }

    const SherpaOnnxOfflineRecognizer *recognizer_ = nullptr;
    bool gpu_ = false; ///< the model runs on DirectML: clips are padded to a few lengths
    const SherpaOnnxVoiceActivityDetector *vad_ = nullptr;
    std::size_t fed_ = 0;                    ///< samples fed since the detector was last reset
    std::size_t base_ = 0;                   ///< samples before that reset, dropped ones included
    std::atomic<std::size_t> receivedAt_{0}; ///< emission audio clock, also read by the partial worker

    // The unfinished line (partialInterval_ > 0).
    double partialInterval_ = 0.0;
    std::vector<float> recent_;   ///< the latest audio, for decoding the speech so far
    std::size_t recentBase_ = 0;  ///< the clock of recent_[0]
    bool inSpeech_ = false;       ///< the detector says someone is speaking
    std::size_t speechStart_ = 0; ///< the clock where the speech so far began
    std::size_t finalEnd_ = 0;    ///< the clock where the last final line ended
    std::size_t nextPartial_ = 0; ///< decode the speech so far again at this clock
    std::string lastPartial_;     ///< so an unchanged unfinished line is not said twice (emitMutex_)

    /// The speech so far, cut for the unfinished-line thread.
    struct Job
    {
        std::vector<float> samples;
        std::size_t from = 0;
        std::size_t now = 0;
        std::uint64_t generation = 0;
        Clock::time_point queuedAt{};
    };
    std::thread worker_;
    std::mutex jobMutex_;
    std::condition_variable jobReady_;
    Job job_;
    bool hasJob_ = false;
    bool stopping_ = false;
    std::mutex emitMutex_;  ///< lines are said, and the generation moved, under this
    DecodeLane decodeLane_; ///< final work invalidates queued partials before taking its turn
    std::atomic<double> lastDecodeSeconds_{0.0};
};

class OnlineRecognizer final : public Recognizer
{
  public:
    OnlineRecognizer(const ModelConfig &config, int threads, const std::string &provider)
    {
        const std::string encoder = config.path("encoder");
        const std::string decoder = config.path("decoder");
        const std::string joiner = config.path("joiner");
        const std::string tokens = config.path("tokens");
        language_ = config.options.value("language", std::string());

        SherpaOnnxOnlineRecognizerConfig rc;
        std::memset(&rc, 0, sizeof(rc));
        rc.feat_config.sample_rate = kSampleRate;
        rc.feat_config.feature_dim = 80;
        rc.model_config.transducer.encoder = encoder.c_str();
        rc.model_config.transducer.decoder = decoder.c_str();
        rc.model_config.transducer.joiner = joiner.c_str();
        rc.model_config.tokens = tokens.c_str();
        rc.model_config.num_threads = threads;
        rc.model_config.provider = provider.c_str();
        rc.decoding_method = "greedy_search";
        rc.enable_endpoint = 1;
        rc.rule1_min_trailing_silence = 2.4f; // [H] until the bench
        rc.rule2_min_trailing_silence = 0.8f; // [H]
        rc.rule3_min_utterance_length = 20.0f;
        recognizer_ = SherpaOnnxCreateOnlineRecognizer(&rc);
        if (recognizer_ == nullptr)
        {
            throw ModelError("runtime", "the library refused to load " + config.name);
        }
        openStream();
    }

    ~OnlineRecognizer() override
    {
        SherpaOnnxDestroyOnlineStream(stream_);
        SherpaOnnxDestroyOnlineRecognizer(recognizer_);
    }

    void feed(const float *samples, std::size_t count) override
    {
        SherpaOnnxOnlineStreamAcceptWaveform(stream_, kSampleRate, samples, static_cast<int32_t>(count));
        fed_ += count;
        pump();
    }

    void flush() override
    {
        // A streaming model decodes a chunk only once it has the audio after
        // it too (chunk plus look-ahead), so the end of the input is padded
        // with silence; without it the last words of every utterance, and
        // all of a short one, were never decoded (CER 32% on short Tatoeba
        // sentences, against 4% for the offline models). [H] length.
        const std::vector<float> tail(static_cast<std::size_t>(kTailPaddingSeconds * kSampleRate), 0.0f);
        SherpaOnnxOnlineStreamAcceptWaveform(stream_, kSampleRate, tail.data(), static_cast<int32_t>(tail.size()));
        SherpaOnnxOnlineStreamInputFinished(stream_);
        pump();
        finishUtterance();
        // A finished stream takes no more audio: start another.
        SherpaOnnxDestroyOnlineStream(stream_);
        openStream();
    }

    void skip(std::size_t count) override
    {
        finishUtterance();
        SherpaOnnxOnlineStreamReset(recognizer_, stream_);
        fed_ += count;
        start_ = fed_;
    }

  private:
    void openStream()
    {
        stream_ = SherpaOnnxCreateOnlineStream(recognizer_);
        if (!language_.empty())
        {
            SherpaOnnxOnlineStreamSetOption(stream_, "language", language_.c_str());
        }
    }

    std::string currentText()
    {
        const char *json = SherpaOnnxGetOnlineStreamResultAsJson(recognizer_, stream_);
        std::string text = trimmed(textOf(json));
        SherpaOnnxDestroyOnlineStreamResultJson(json);
        return text;
    }

    void pump()
    {
        while (SherpaOnnxIsOnlineStreamReady(recognizer_, stream_) != 0)
        {
            SherpaOnnxDecodeOnlineStream(recognizer_, stream_);
        }
        const std::string text = currentText();
        if (!text.empty() && text != partial_)
        {
            partial_ = text;
            emit({seconds(start_), seconds(fed_), text, false, seconds(fed_)});
        }
        if (SherpaOnnxOnlineStreamIsEndpoint(recognizer_, stream_) != 0)
        {
            finishUtterance();
            SherpaOnnxOnlineStreamReset(recognizer_, stream_);
        }
    }

    /// The pending text becomes a final line.
    void finishUtterance()
    {
        const std::string text = currentText();
        if (!text.empty())
        {
            emit({seconds(start_), seconds(fed_), text, true, seconds(fed_)});
        }
        partial_.clear();
        start_ = fed_;
    }

    static double seconds(std::size_t samples)
    {
        return static_cast<double>(samples) / kSampleRate;
    }

    const SherpaOnnxOnlineRecognizer *recognizer_ = nullptr;
    const SherpaOnnxOnlineStream *stream_ = nullptr;
    std::string language_;
    std::string partial_;
    std::size_t fed_ = 0;
    std::size_t start_ = 0;
};
} // namespace

std::unique_ptr<Recognizer> Recognizer::create(const ModelConfig &config, int threads, double partialInterval,
                                               const std::string &provider)
{
    if (config.streaming())
    {
        return std::make_unique<OnlineRecognizer>(config, threads, provider);
    }
    return std::make_unique<OfflineRecognizer>(config, threads, partialInterval, provider);
}
} // namespace KaiwaAsr
