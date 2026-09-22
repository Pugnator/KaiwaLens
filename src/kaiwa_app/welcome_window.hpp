/**
 * @file welcome_window.hpp
 * @brief The first thing a new install shows, and the first thing an update
 *        shows. Two screens, one module, because they share a trigger.
 *
 * Which of them appears is `Release::decideGreeting`, and that is a total
 * function with its own tests. This file is the window: it draws the answer
 * and records that the answer was given.
 *
 * The tour is interactive in the one way that is worth anything — it asks
 * the learner to press the real shortcut and waits until they do. It does
 * not simulate the capture, and it does not show a picture of a capture. A
 * step is complete when the application actually entered that mode, which
 * is why `noteMode` exists: the tour is not on screen while the thing it
 * asked for is happening.
 */
#pragma once

#include "kaiwa_app.hpp"

namespace KaiwaUI::Welcome
{

/// Decide, once, what this launch has earned. Call after settings are
/// loaded and before the main loop.
void armAtStartup();

/// Whether a greeting wants the screen. Checked from Idle only, so it can
/// never interrupt a capture.
bool active();

/// Open on demand, from Settings. The tour is worth rereading and the notes
/// are worth finding again, so neither is once-only.
void showTour();
void showWhatsNew();

/// Record the mode the application is in, once per frame.
///
/// The tour asks the learner to press a real hotkey, and the moment they do,
/// the tour is no longer the thing being drawn. This is how it finds out
/// that the step was completed while it was not looking.
void noteMode(KaiwaMode mode);

/// One frame. Call only while active().
void draw();

} // namespace KaiwaUI::Welcome
