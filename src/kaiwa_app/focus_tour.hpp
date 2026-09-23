/**
 * @file focus_tour.hpp
 * @brief The focus tour's controller (spec 023): the one place that joins
 *        the step machine, the anchor board, the layout and the layer.
 *
 * Surfaces talk to it in one line each - `FocusTour::note(Event::X)` where
 * the real action happens. Every call is a no-op when no tour is running,
 * so a surface never has to ask first.
 *
 * Main thread: `tick` draws native windows and reads ImGui-reported
 * anchors. `note` takes a lock and may be called from anywhere.
 */

#pragma once

#include "kaiwa_app.hpp"
#include "tour_model.hpp"

#include <string_view>

namespace FocusTour
{

/// A real action happened (research R5).
void note(Tour::Event event, std::string_view detail = {});

/// A capture came back with nothing Japanese in it (US1 acceptance 5):
/// the capture step stays, and says why.
void noteNoJapanese();

/// Called each frame with the current mode; turns reaching a capture or
/// watch mode into the events the steps wait for.
void noteMode(KaiwaMode mode);

/// Start (or resume, or replay) @p chapter.
void start(Tour::ChapterId chapter);

/// Start the reading chapter if this learner should get it without asking
/// (FR-017, FR-018). Checked once per session.
void maybeAutoStart();

bool running();

/// Once per frame, after the frame's windows are drawn.
void tick();

/// At exit.
void shutdown();

#ifdef KAIWA_UI_TESTS
/// Press one of the caption's buttons from a test. They live on a native
/// window the test engine cannot click, and synthetic input is not used in
/// this codebase (constitution, Automation safety). Consumed by the next
/// tick exactly as a real press would be. Values are FocusLayer::Action.
void pressForTests(int action);
#endif

} // namespace FocusTour
