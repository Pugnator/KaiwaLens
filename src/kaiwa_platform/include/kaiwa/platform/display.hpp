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

/// A point in @p window's client area (its drawing surface, where ImGui
/// draws) in desktop coordinates.
std::pair<int, int> clientToDesktop(GLFWwindow *window, int x, int y);

/// @p window's outer rectangle - frame included - in desktop coordinates;
/// empty when it cannot be read.
Rect windowRect(GLFWwindow *window);

/// @p window is shown (not hidden, not minimised to the tray).
bool isVisible(GLFWwindow *window);

/// The primary button is down right now, wherever the pointer is.
bool primaryButtonDown();

} // namespace Kaiwa::Platform::Display
