/// @file display.hpp
/// @brief Monitors, their scale, and the pointer (spec 026 R4).
#pragma once

#include "kaiwa/platform/capture.hpp"

#include <optional>
#include <utility>

struct GLFWwindow;
struct GLFWmonitor;

namespace Kaiwa::Platform::Display
{

/// The pointer in desktop coordinates, wherever it is - or nothing where
/// the system does not say (over another application's window on a
/// Wayland session). Callers must have an answer for nothing.
std::optional<std::pair<int, int>> pointer();

/// The monitor the learner is working on: under the pointer where it is
/// known, else the primary.
GLFWmonitor *monitorAtPointer();

/// Physical pixels per logical pixel on @p monitor.
float scale(GLFWmonitor *monitor);

/// @p window's outer rectangle in desktop coordinates, and whether it is
/// shown.
Rect windowRect(GLFWwindow *window);
bool isVisible(GLFWwindow *window);

/// The primary button is down right now, wherever the pointer is.
bool primaryButtonDown();

} // namespace Kaiwa::Platform::Display
