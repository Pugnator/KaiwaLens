/**
 * @file capture_toast.hh
 * @brief The small note above a capture (#278): "Recognizing…", and why
 *        nothing came of it when nothing did.
 *
 * Drawn with ImGui in a window of its own on every system (spec 026 T081,
 * research R9): until then it was a native Windows window, and elsewhere
 * the status only reached the log. It never takes focus, and clicks pass
 * through it.
 */
#pragma once

#include <cstdint>
#include <string>

namespace CaptureToast
{

/// Show @p text with its top-left corner at screen pixel (@p x, @p y),
/// replacing whatever it said before. @p error colours it as a failure.
/// With @p seconds above zero it goes away by itself after that long;
/// without, it stays until the caller hides it.
void show(const std::string &text, bool error, int32_t x, int32_t y, float seconds = 0.0f);

void hide();

/// Hides it only while it still says @p text: a caller taking back its own
/// message leaves one shown since by someone else.
void hideIf(const std::string &text);

bool visible();

/// Its size in screen pixels while shown, and whether it holds the
/// keyboard focus - which it must never do. For the interface tests.
struct Snapshot
{
    bool shown = false;
    int32_t width = 0;
    int32_t height = 0;
    bool tookFocus = false;
    std::string text; ///< what it says, while shown
};
Snapshot snapshot();

/// Once per frame, after the main window's: draws only when it changed.
void frame();

/// At exit, before GLFW goes.
void shutdown();

} // namespace CaptureToast
