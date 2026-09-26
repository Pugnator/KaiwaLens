/// @file capture.hpp
/// @brief Reading what is on the screen (spec 026 R5, data-model.md "Image").
#pragma once

#include "kaiwa/platform/events.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

struct Rect
{
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    bool empty() const
    {
        return width <= 0 || height <= 0;
    }
    bool operator==(const Rect &) const = default;
};

/// Pixels as BGRA, 8 bits each: what GDI, XShm and a PipeWire stream all
/// give without converting on the common path.
struct Image
{
    int width = 0;
    int height = 0;
    int stride = 0; ///< bytes per row
    std::vector<std::uint8_t> pixels;
    int originX = 0; ///< desktop coordinates of pixel (0,0)
    int originY = 0;
    float scale = 1.0f; ///< physical pixels per desktop unit (research R4)

    bool empty() const
    {
        return width <= 0 || height <= 0 || pixels.empty();
    }
};

namespace ScreenCapture
{

/// What is on screen inside @p area (desktop coordinates). An empty Image
/// with a reason when the system refused or cannot: never a black or blank
/// image presented as a capture (FR-007).
Image grab(const Rect &area);

/// Why the last grab() came back empty.
std::string lastError();

ServiceState state();

} // namespace ScreenCapture

} // namespace Kaiwa::Platform
