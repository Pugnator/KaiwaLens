/**
 * @file tour_window.hh
 * @brief The tour: a screen of the main window, a pretend desktop on it,
 *        each step shown and then done by the learner (spec 031 T009,
 *        T023; docs/tour_design_decisions.md TD-1).
 *
 * Nothing live is used (FR-002): the words come from the mock set, the
 * shortcut is only read from the settings, nothing is captured, looked up,
 * registered or spoken. What the tour keeps is the learner's progress
 * (tour.<chapter> in the settings) and its local record (tour_record.txt).
 */

#pragma once

#include "tour_model.hh"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>

namespace Tour::Window
{

/// Open the tour at @p chapter: it resumes where the learner left it, or
/// starts it from its first step (a finished chapter replays).
void start(ChapterId chapter);

/// Open the tour where the learner is in it: the chapter in progress, else
/// the first not done, else the reading chapter again (the notification
/// area's and Settings' Show me around, T039).
void startWhereLeft();

/// Whether the tour is on screen.
bool open();

/// Open the reading chapter by itself, once a session, when the learner has
/// never started it and did not finish spec 023's tour (contracts/
/// tour-record.md, FR-015, FR-017). The caller checks that the first-run
/// setup is answered and nothing else wants the screen.
void maybeAutoStart();

/// Leave the tour, keeping its place; the record says why (@p reason:
/// "" for the learner's Leave, "closed", "other_screen").
void leave(const std::string &reason = {});

/// A KaiwaLens shortcut arrived from the system while the tour is open
/// (FR-011): it acts on the tour, never on the real feature.
void onShortcut(int32_t hotkeyId);

/// The window again, in front (a second start of KaiwaLens, FR-024), on
/// its next frame: from any thread, since only the window's own may move it.
void bringForward();

/// Draw it. The main loop calls this in KaiwaMode::Tour.
void draw();

/// What the interface tests read.
struct Snapshot
{
    bool open = false;
    std::string step;
    int32_t stepIndex = -1;
    int32_t stepCount = 0;
    /// The current step's demonstration is still playing.
    bool demoPlaying = false;
    /// The canvas is drawn (not the "make the window larger" line).
    bool canvasShown = false;
    /// Milliseconds from start() to the first drawn frame (SC-004).
    std::optional<double> openedMs;
    /// What the pretend screen shows.
    bool captureArmed = false;
    bool popupsShown = false;
    bool cardOpen = false;
    /// The first page line and the first word, in screen pixels, for a test
    /// to draw over and point at.
    float lineMinX = 0, lineMinY = 0, lineMaxX = 0, lineMaxY = 0;
    float wordX = 0, wordY = 0;
    /// The pretend card's parts ("pitch", "tab.kanji", "strokes.0", "hear"):
    /// their centres in screen pixels.
    std::map<std::string, std::pair<float, float>> parts;
    /// The pretend card's page: 0 word, 1 kanji, 2 examples.
    int32_t cardPage = 0;
    /// The chapter was resumed part-way and offers to start over.
    bool resumed = false;
};
Snapshot snapshot();

} // namespace Tour::Window
