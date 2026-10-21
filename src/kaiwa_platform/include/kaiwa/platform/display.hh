/// @file display.hh
/// @brief Monitors, their scale, and the pointer (spec 026 R4).
#pragma once

#include "kaiwa/platform/capture.hh"

#include <cstdint>
#include <optional>
#include <utility>

struct GLFWwindow;
struct GLFWmonitor;

namespace Kaiwa::Platform::Display
{

/// The pointer in desktop coordinates, wherever it is - or nothing where
/// the system does not say (over another application's window on a
/// Wayland session). Callers must have an answer for nothing.
std::optional<std::pair<int32_t, int32_t>> pointer();

/// The monitor the learner is working on: under the pointer where it is
/// known, else the primary.
GLFWmonitor *monitorAtPointer();

/// Physical pixels per logical pixel on @p monitor.
float scale(GLFWmonitor *monitor);

/// A point in @p window's client area (its drawing surface, where ImGui
/// draws) in desktop coordinates.
std::pair<int32_t, int32_t> clientToDesktop(GLFWwindow *window, int32_t x, int32_t y);

/// @p window's outer rectangle - frame included - in desktop coordinates;
/// empty when it cannot be read.
Rect windowRect(GLFWwindow *window);

/// @p window is shown (not hidden, not minimised to the tray).
bool isVisible(GLFWwindow *window);

/// The primary button is down right now, wherever the pointer is.
bool primaryButtonDown();

/// Escape is down right now, whichever window has the keyboard. Only where the
/// system says so without a permission (Windows); false elsewhere, where the
/// card's own window takes the key.
bool escapeDown();

/// A key other than Escape, or any mouse button, is down right now, whichever
/// window has it: the learner is doing something. Where escapeDown() is.
bool otherInputDown();

/// The modifier keys the lookup key can be (spec 067, contracts/lookup-input.md).
enum class Modifier : uint8_t
{
    Shift,
    Ctrl,
    Alt,
    Super
};

/// Whether @p m is held right now, wherever the keyboard focus is. nullopt:
/// this session cannot tell (Wayland, outside KaiwaLens's own windows).
std::optional<bool> modifierHeld(Modifier m);

/// Lens Mode holds @p m by itself (spec 068, research R3). On Windows a bare
/// Alt (or Windows key) press and release opens the foreground application's
/// menu (the Start menu); this tells the foreground application the key was
/// part of a combination, with one keystroke of an unassigned key, sent only to
/// a foreground window that is not KaiwaLens's. Call once, on the press.
/// Returns whether anything was sent; elsewhere a bare modifier opens nothing,
/// and it sends nothing.
bool maskModifierRelease(Modifier m);

} // namespace Kaiwa::Platform::Display
