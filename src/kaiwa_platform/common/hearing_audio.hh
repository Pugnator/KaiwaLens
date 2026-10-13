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

} // namespace Kaiwa::Platform::Hearing::Audio
