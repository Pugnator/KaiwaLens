/**
 * @file tour_screen.hh
 * @brief Drawing the pretend screen, and reading what the learner does on
 *        it (spec 031 T018, T019, T021). The state it draws is
 *        tour_screen_state's; this decides nothing.
 *
 * The pretend screen is a picture of a desktop, framed so nobody mistakes
 * it for their own (FR-021), on a canvas of 1280 x 800 [H] scaled to the
 * window. On it the real popups and the real word card draw from the mock
 * set (popup_draw, card_body), so what is learned here is what the learner
 * will meet.
 */

#pragma once

#include "card_body.hh"
#include "imgui.h"
#include "popup_draw.hh"
#include "tour/tour_demos.hh"
#include "tour/tour_mock.hh"
#include "tour/tour_screen_state.hh"
#include "tour/tour_timeline.hh"

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Tour
{

/// The canvas on the window: where its corner is and how much it is scaled.
struct Canvas
{
    ImVec2 origin;
    float scale = 1.0f;

    ImVec2 toScreen(CanvasPoint p) const
    {
        return {origin.x + p.x * scale, origin.y + p.y * scale};
    }
    CanvasPoint toCanvas(ImVec2 p) const
    {
        return {(p.x - origin.x) / scale, (p.y - origin.y) / scale};
    }
    ImVec2 size() const
    {
        return {kCanvasWidth * scale, kCanvasHeight * scale};
    }
};

/// Something the learner did on the pretend screen.
struct LearnerAct
{
    Event event = Event::ShortcutPressed;
    std::string detail;
};

/// Where the system keeps the notification area on the pretend desktop.
enum class TrayPlace
{
    /// Windows: the taskbar corner, bottom right.
    TaskbarCorner,
    /// macOS: the menu bar, top right.
    MenuBar,
    /// GNOME and other Linux desktops: the top bar, right.
    TopBar,
};

/// What the drawing keeps between frames.
struct ScreenDrawState
{
    bool dragging = false;
    CanvasPoint dragFrom;
    bool demoPressed = false;
    CanvasPoint demoDragFrom;
    KaiwaUI::Popups::SetState popups;
    KaiwaUI::Card::State card;
    /// The pretend search's text, and the pretend reading-line switch.
    std::string searchText;
    bool stripSwitch = true;
};

/// What the drawing needs from the window around it.
struct ScreenContext
{
    const MockSet *set = nullptr;
    /// The interface language, for the mock's meanings.
    std::string language;
    /// The tour's clock, seconds.
    float now = 0.0f;
    /// The demonstration at this instant; null when none is playing.
    const Frame *demo = nullptr;
    /// A setting's shortcut as the learner's system writes it (FR-010).
    std::function<std::string(const std::string &setting)> shortcutText;
    TrayPlace trayPlace = TrayPlace::TaskbarCorner;
    /// The learner's shortcuts as the real Settings list them: {shortcut as
    /// shown, phrase key of what it does}.
    std::vector<std::pair<std::string, std::string>> shortcuts;
};

/// Draw @p screen on @p canvas in the current window and return what the
/// learner did this frame. @p geometry is filled with where things landed.
std::vector<LearnerAct> drawScreen(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                                   SceneGeometry &geometry, ScreenDrawState &state);

} // namespace Tour
