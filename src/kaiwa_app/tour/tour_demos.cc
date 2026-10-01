/**
 * @file tour_demos.cc
 * @brief Each step's demonstration (spec 031 T022). See the header.
 *
 * Pace: FR-012 asks for 2-6 s per action [H]; each demonstration below is one
 * action at about that, with a moment to read the result before it ends.
 */

#include "tour_demos.hh"

#include <algorithm>

namespace Tour
{

std::string demoEvent(std::string_view name, std::string_view detail)
{
    std::string out(name);
    if (!detail.empty())
    {
        out += ':';
        out += detail;
    }
    return out;
}

namespace
{
/// The box a demonstration draws: around every line of text, with a margin.
CanvasRect aroundText(const SceneGeometry &geometry)
{
    CanvasRect box{{kCanvasWidth * 0.2f, kCanvasHeight * 0.3f}, {kCanvasWidth * 0.5f, kCanvasHeight * 0.5f}};
    if (!geometry.textLines.empty())
    {
        box = geometry.textLines.front();
        for (const CanvasRect &line : geometry.textLines)
        {
            box.min.x = std::min(box.min.x, line.min.x);
            box.min.y = std::min(box.min.y, line.min.y);
            box.max.x = std::max(box.max.x, line.max.x);
            box.max.y = std::max(box.max.y, line.max.y);
        }
    }
    constexpr float kMargin = 18.0f;
    box.min = {box.min.x - kMargin, box.min.y - kMargin};
    box.max = {box.max.x + kMargin, box.max.y + kMargin};
    return box;
}
} // namespace

Timeline demoFor(std::string_view id, const SceneGeometry &geometry)
{
    const CanvasPoint rest = geometry.rest;
    if (id == "reading.shortcut")
    {
        // The combination held, then what it does: the screen waits for a box.
        return Timeline({Keyframe::wait(0.6f), Keyframe::chord("hotkeys.capture", 1.4f),
                         Keyframe::emit(demoEvent("ShortcutPressed", "capture")), Keyframe::wait(1.6f)},
                        rest);
    }
    if (id == "reading.draw")
    {
        const CanvasRect box = aroundText(geometry);
        return Timeline({Keyframe::move(box.min, 1.2f), Keyframe::drag(box.min, box.max, 2.0f),
                         Keyframe::emit(demoEvent("BoxOverText")), Keyframe::wait(1.8f)},
                        rest);
    }
    if (id == "reading.words")
    {
        if (geometry.words.empty())
        {
            return Timeline({Keyframe::wait(1.0f)}, rest);
        }
        const auto &first = geometry.words.front();
        return Timeline({Keyframe::move(first.at.centre(), 1.6f), Keyframe::wait(0.5f),
                         Keyframe::emit(demoEvent("WordPointed", first.word)), Keyframe::wait(2.2f)},
                        rest);
    }
    return Timeline({}, rest);
}

} // namespace Tour
