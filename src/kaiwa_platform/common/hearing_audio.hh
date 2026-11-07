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

/// A packet-continuous, band-limited mono resampler. A polyphase Blackman
/// windowed-sinc low-pass filter prevents high frequencies folding into speech
/// when Windows hands over 48 kHz. Coefficients are prepared once per rate pair.
/// feed() retains the filter look-ahead; flush() emits the tail and resets it.
class Resampler
{
  public:
    Resampler(int from, int to);

    [[nodiscard]] std::vector<std::int16_t> feed(const std::int16_t *samples, std::size_t count);

    [[nodiscard]] std::vector<std::int16_t> flush();

  private:
    std::vector<std::int16_t> render(bool finished);
    int from_ = 1; // rate ratio in lowest terms; one coefficient bank per phase
    int to_ = 1;
    int radius_ = 0;
    std::vector<std::vector<double>> weights_;
    std::vector<std::int16_t> input_;
    std::int64_t base_ = 0; // absolute sample index of input_[0]
    std::int64_t received_ = 0;
    std::int64_t position_ = 0; // next output position in input samples * to_
};

} // namespace Kaiwa::Platform::Hearing::Audio
