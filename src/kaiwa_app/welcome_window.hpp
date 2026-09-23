/**
 * @file welcome_window.hpp
 * @brief What an update shows, and the door into the focus tour.
 *
 * Which greeting a launch has earned is `Release::decideGreeting`, a total
 * function with its own tests. For an update it is What's New, drawn here.
 * For a first run it is the focus tour (spec 023), which lives in
 * focus_tour and starts itself once the dictionaries are in; the five-page
 * tour this file used to draw is gone (FR-019).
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

/// Open on demand, from Settings or What's New. `showTour` starts the focus
/// tour's reading chapter - resuming it if the learner left part-way.
void showTour();
void showWhatsNew();

/// One frame. Call only while active().
void draw();

} // namespace KaiwaUI::Welcome
