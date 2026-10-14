#include "hearing_audio.hh"

#include <algorithm>
#include <cmath>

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
    : step_(from > 0 && to > 0 ? static_cast<double>(from) / static_cast<double>(to) : 1.0)
{
}

std::vector<std::int16_t> Resampler::feed(const std::int16_t *samples, std::size_t count)
{
    std::vector<std::int16_t> out;
    if (samples == nullptr || count == 0)
    {
        return out;
    }
    // The previous call's last sample first, so the first output of this
    // one can sit between it and this call's first.
    std::vector<std::int16_t> line;
    line.reserve(count + 1);
    if (primed_)
    {
        line.push_back(last_);
    }
    line.insert(line.end(), samples, samples + count);
    const double end = static_cast<double>(line.size() - 1);
    out.reserve(static_cast<std::size_t>(static_cast<double>(count) / step_) + 2);
    double at = position_;
    for (; at < end; at += step_)
    {
        const auto i = static_cast<std::size_t>(at);
        const double fraction = at - static_cast<double>(i);
        const double value = line[i] + (line[i + 1] - line[i]) * fraction;
        out.push_back(static_cast<std::int16_t>(std::lround(value)));
    }
    // Past the end by what is left over: measured from the sample kept,
    // which is the next call's first.
    position_ = at - end;
    last_ = line.back();
    primed_ = true;
    return out;
}

} // namespace Kaiwa::Platform::Hearing::Audio
