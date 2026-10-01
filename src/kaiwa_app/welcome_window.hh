/**
 * @file welcome_window.hh
 * @brief What an update shows, and the door into the tour.
 *
 * Which greeting a launch has earned is `Release::decideGreeting`, a total
 * function with its own tests. For an update it is What's New, drawn here.
 * For a first run it is the tour on its pretend screen (spec 031), which
 * lives in tour/tour_window and opens itself once setup is answered.
 */
#pragma once

#include "kaiwa_app.hh"

namespace KaiwaUI::Welcome
{

/// Decide, once, what this launch has earned. Call after settings are
/// loaded and before the main loop.
void armAtStartup();

/// Whether a greeting wants the screen. Checked from Idle only, so it can
/// never interrupt a capture.
bool active();

/// Open on demand, from Settings or What's New. `showTour` starts the focus
/// tour's reading chapter - resuming it if the learner left part-way.
void showTour();
void showWhatsNew();

/// One frame. Call only while active().
void draw();

} // namespace KaiwaUI::Welcome
