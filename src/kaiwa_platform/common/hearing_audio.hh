/// @file hearing_audio.hh
/// @brief The portable half of hearing (spec 065): what the systems hand
/// over becomes mono 16-bit, whatever it was. Plain C++, tested on every
/// system.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Kaiwa::Platform::Hearing::Audio
{

/// Float samples to 16-bit with clipping: -1 is -32768, +1 is 32767.
[[nodiscard]] std::int16_t toPcm16(float sample);

/// @p frames frames of @p channels interleaved channels (L R L R ...),
/// averaged to mono.
[[nodiscard]] std::vector<std::int16_t> mixInterleaved(const float *samples, std::size_t frames, int channels);

/// @p channels separate planes of @p frames samples each, averaged to mono.
[[nodiscard]] std::vector<std::int16_t> mixPlanar(const float *const *planes, std::size_t frames, int channels);

/// A mono stream from one rate to another, by linear interpolation: enough
/// for speech at 16 kHz from a system that will only give 44.1 or 48 kHz
/// (Windows, when it refuses to convert itself). Its place between samples
/// is carried from one call to the next, so the packets a system hands over
/// join without a click or a lost sample.
class Resampler
{
  public:
    Resampler(int from, int to);

    [[nodiscard]] std::vector<std::int16_t> feed(const std::int16_t *samples, std::size_t count);

  private:
    double step_;         ///< input samples per output sample
    double position_ = 0; ///< the next output's place, from the last input sample kept
    std::int16_t last_ = 0;
    bool primed_ = false; ///< last_ holds the previous call's last sample
};

} // namespace Kaiwa::Platform::Hearing::Audio
