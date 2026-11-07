#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <bit>
#include <cstdint>

namespace Kaiwa::OCR
{
/// A detector loss says nothing about recognition, nor does a small batch
/// establish the best device for a large one. Keep their observations apart.
class GpuRacePolicy
{
  public:
    enum class Stage
    {
        Detection,
        Recognition
    };

    enum class Choice
    {
        Probe,
        Cpu,
        Gpu
    };
    Choice choice(Stage stage, int64_t work, int64_t nowMs) const
    {
        const auto &history = history_[index(stage)][bucket(work)];
        return nowMs < history.validUntil.load() ? history.winner.load() : Choice::Probe;
    }
    /// Three simultaneous probes bound calibration even when winners alternate.
    bool observe(Stage stage, int64_t work, bool gpuWon, int64_t nowMs)
    {
        auto &history = history_[index(stage)][bucket(work)];
        if (gpuWon)
        {
            ++history.gpuWins;
        }
        // [H] Three samples and five minutes; revisit with wider hardware data.
        if (history.samples.fetch_add(1) + 1 < 3)
        {
            return false;
        }
        history.winner = history.gpuWins.load() >= 2 ? Choice::Gpu : Choice::Cpu;
        history.samples = 0;
        history.gpuWins = 0;
        history.validUntil = nowMs + 5 * 60 * 1000;
        return true;
    }
    void forget(Stage stage, int64_t work)
    {
        auto &history = history_[index(stage)][bucket(work)];
        history.samples = 0;
        history.gpuWins = 0;
        history.validUntil = 0;
    }
    void reset()
    {
        for (auto &stage : history_)
        {
            for (auto &history : stage)
            {
                history.samples = 0;
                history.gpuWins = 0;
                history.validUntil = 0;
            }
        }
    }

  private:
    static std::size_t index(Stage stage)
    {
        return static_cast<std::size_t>(stage);
    }
    static std::size_t bucket(int64_t work)
    {
        // Power-of-two size ranges; no assumption about which device wins.
        return (std::min)(std::size_t{32}, static_cast<std::size_t>(
                                               std::bit_width(static_cast<uint64_t>((std::max)(int64_t{0}, work)))));
    }
    struct History
    {
        std::atomic<int> samples{0}, gpuWins{0};
        std::atomic<int64_t> validUntil{0};
        std::atomic<Choice> winner{Choice::Cpu};
    };
    std::array<std::array<History, 33>, 2> history_;
};
} // namespace Kaiwa::OCR
