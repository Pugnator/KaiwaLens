/**
 * @file recognizer.hh
 * @brief One interface over the four model kinds (spec 065): the offline
 * kinds behind a voice activity detector, and the streaming kind with
 * partial text. Audio is 16 kHz mono float; time is seconds of audio fed.
 */

#pragma once

#include <cstddef>
#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "model_config.hh"

namespace KaiwaAsr
{
constexpr int kSampleRate = 16000;

struct Line
{
    double t0 = 0.0;
    double t1 = 0.0;
    std::string text;
    bool final = true;
    /// Seconds of audio that had been fed when the line was emitted: how late
    /// the line is on the audio's own clock (the detector waits for silence).
    double at = 0.0;
    // Wall-clock stages, separate from the audio clock above. Empty when a
    // recognizer does not expose a stage. Delivery is stamped by the UI lane.
    std::chrono::steady_clock::time_point queuedAt{}, decodeStartedAt{}, emittedAt{}, deliveredAt{};
};

class Recognizer
{
  public:
    using Sink = std::function<void(const Line &)>;

    virtual ~Recognizer() = default;

    /// Throws ModelError("runtime") when the library refuses the model.
    /// @p partialInterval (offline kinds, seconds; 0 = off): while the voice
    /// detector says someone is speaking, the speech so far is decoded again
    /// this often and emitted as an unfinished line, so text shows during a
    /// long sentence and not only after its end. The final line replaces them.
    /// @p provider is where the model runs: "cpu", or "directml" (Windows,
    /// on an onnxruntime with DirectML; sherpa-onnx falls back to the CPU
    /// elsewhere and says so on its own log). The voice detector stays on the
    /// CPU: it is small and runs every 32 ms.
    static std::unique_ptr<Recognizer> create(const ModelConfig &config, int threads, double partialInterval = 0.0,
                                              const std::string &provider = "cpu");

    void setSink(Sink sink)
    {
        sink_ = std::move(sink);
    }

    /// More audio, 16 kHz mono in [-1, 1].
    virtual void feed(const float *samples, std::size_t count) = 0;
    /// The stream ended or paused: finish what is pending.
    virtual void flush() = 0;
    /// @p count samples were dropped unrecognised: keep time honest.
    virtual void skip(std::size_t count) = 0;
    /// Whole-utterance recognition for the offline kinds, no detector in
    /// between; nullopt where the kind or the length does not allow it.
    virtual std::optional<std::string> decodeWhole(const float *, std::size_t)
    {
        return std::nullopt;
    }

  protected:
    void emit(Line line)
    {
        line.emittedAt = std::chrono::steady_clock::now();
        if (sink_)
        {
            sink_(line);
        }
    }

  private:
    Sink sink_;
};
} // namespace KaiwaAsr
