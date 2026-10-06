/// @file capture.hh
/// @brief Reading what is on the screen (spec 026 R5, data-model.md "Image").
#pragma once

#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

struct Rect
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;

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
    int32_t width = 0;
    int32_t height = 0;
    int32_t stride = 0; ///< bytes per row
    std::vector<std::uint8_t> pixels;
    int32_t originX = 0; ///< desktop coordinates of pixel (0,0)
    int32_t originY = 0;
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

/// Whether the system lets this program read the screen now. macOS guards
/// it with the Screen Recording permission (spec 028 T032); elsewhere it is
/// always true, and a desktop that asks does so inside grab().
bool permitted();

/// Ask the system for that permission: on macOS its own prompt, the first
/// time only, and the program's entry in System Settings. On a Linux portal
/// desktop, after the learner refused the sharing dialog (or the desktop
/// stopped sharing), grab() asks nothing until this is called on the
/// learner's next action (spec 032 T021). Nothing on Windows. The
/// application explains first (FR-006); grab() never asks by itself.
void askPermission();

} // namespace ScreenCapture

} // namespace Kaiwa::Platform
