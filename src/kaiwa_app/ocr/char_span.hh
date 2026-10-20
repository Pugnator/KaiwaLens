/// @file char_span.hh
/// @brief Where each recognised character sits along its line (spec 067,
/// research R8): what turns a pointer position into a character.
#pragma once

#include <cstdint>

namespace Kaiwa::OCR
{

/// One character of a recognised line. @p byteOffset is where it starts in
/// the line's UTF-8 text; @p start and @p end are 0..1 of the line's length,
/// along its reading direction. The spans of a line tile it: each ends where
/// the next begins.
struct CharSpan
{
    uint32_t byteOffset = 0;
    float start = 0.0f;
    float end = 0.0f;
};

} // namespace Kaiwa::OCR
