#include "hearing_audio.hh"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace Kaiwa::Platform::Hearing::Audio
{

std::int16_t toPcm16(float sample)
{
    if (!(sample == sample)) // NaN
    {
        return 0;
    }
    const float clipped = std::clamp(sample, -1.0f, 1.0f);
    return static_cast<std::int16_t>(std::lround(clipped * (clipped < 0 ? 32768.0f : 32767.0f)));
}

std::vector<std::int16_t> mixInterleaved(const float *samples, std::size_t frames, int channels)
{
    std::vector<std::int16_t> mono(frames);
    if (samples == nullptr || channels <= 0)
    {
        return mono;
    }
    for (std::size_t i = 0; i < frames; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < channels; ++c)
        {
            sum += samples[i * static_cast<std::size_t>(channels) + static_cast<std::size_t>(c)];
        }
        mono[i] = toPcm16(sum / static_cast<float>(channels));
    }
    return mono;
}

std::vector<std::int16_t> mixPlanar(const float *const *planes, std::size_t frames, int channels)
{
    std::vector<std::int16_t> mono(frames);
    if (planes == nullptr || channels <= 0)
    {
        return mono;
    }
    for (std::size_t i = 0; i < frames; ++i)
    {
        float sum = 0.0f;
        for (int c = 0; c < channels; ++c)
        {
            sum += planes[c][i];
        }
        mono[i] = toPcm16(sum / static_cast<float>(channels));
    }
    return mono;
}

Resampler::Resampler(int from, int to)
{
    if (from > 0 && to > 0)
    {
        const int divisor = std::gcd(from, to);
        from_ = from / divisor;
        to_ = to / divisor;
    }
    if (from_ == to_)
    {
        return;
    }
    const double ratio = std::max(1.0, static_cast<double>(from_) / to_);
    // 90% of the destination Nyquist frequency leaves a transition band.
    // 32 * ratio samples each side: 2 ms look-ahead at 48 -> 16 kHz.
    // The spectral regression checks speech at 1/6 kHz and rejection at 9/12/20 kHz.
    const double cutoff = 0.45 / ratio;
    constexpr double pi = 3.14159265358979323846;
    radius_ = static_cast<int>(std::ceil(32.0 * ratio));
    weights_.resize(static_cast<std::size_t>(to_));
    for (int phase = 0; phase < to_; ++phase)
    {
        auto &weights = weights_[static_cast<std::size_t>(phase)];
        for (int tap = -radius_; tap <= radius_; ++tap)
        {
            const double x = tap - static_cast<double>(phase) / to_;
            const double window = std::abs(x) > radius_
                                      ? 0.0
                                      : 0.42 + 0.5 * std::cos(pi * x / radius_) + 0.08 * std::cos(2 * pi * x / radius_);
            const double sinc = std::abs(x) < 1e-12 ? 2 * cutoff : std::sin(2 * pi * cutoff * x) / (pi * x);
            weights.push_back(window * sinc);
        }
        const double total = std::accumulate(weights.begin(), weights.end(), 0.0);
        for (double &weight : weights)
        {
            weight /= total; // preserve DC at every fractional phase
        }
    }
}

std::vector<std::int16_t> Resampler::feed(const std::int16_t *samples, std::size_t count)
{
    if (samples == nullptr || count == 0)
    {
        return {};
    }
    if (from_ == to_)
    {
        return {samples, samples + count};
    }
    input_.insert(input_.end(), samples, samples + count);
    received_ += static_cast<std::int64_t>(count);
    return render(false);
}

std::vector<std::int16_t> Resampler::flush()
{
    auto out = render(true);
    input_.clear();
    base_ = received_ = position_ = 0;
    return out;
}

std::vector<std::int16_t> Resampler::render(bool finished)
{
    std::vector<std::int16_t> out;
    while (position_ < received_ * to_)
    {
        const std::int64_t center = position_ / to_;
        if (!finished && center + radius_ >= received_)
        {
            break;
        }
        const auto &weights = weights_[static_cast<std::size_t>(position_ % to_)];
        double value = 0;
        for (int tap = -radius_; tap <= radius_; ++tap)
        {
            // Extend the stream's endpoints; never extend a packet boundary.
            const auto at = std::clamp<std::int64_t>(center + tap, 0, received_ - 1);
            value += input_[static_cast<std::size_t>(at - base_)] * weights[static_cast<std::size_t>(tap + radius_)];
        }
        out.push_back(static_cast<std::int16_t>(std::lround(std::clamp(value, -32768.0, 32767.0))));
        position_ += from_;
    }
    const auto keepFrom = std::clamp<std::int64_t>(position_ / to_ - radius_, base_, received_);
    input_.erase(input_.begin(), input_.begin() + static_cast<std::ptrdiff_t>(keepFrom - base_));
    base_ = keepFrom;
    return out;
}

} // namespace Kaiwa::Platform::Hearing::Audio
