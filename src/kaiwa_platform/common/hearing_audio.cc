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

} // namespace Kaiwa::Platform::Hearing::Audio
