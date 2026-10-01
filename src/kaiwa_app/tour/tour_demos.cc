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
    if (id == "watch.shortcut")
    {
        return Timeline({Keyframe::wait(0.6f), Keyframe::chord("hotkeys.watch", 1.4f),
                         Keyframe::emit(demoEvent("ShortcutPressed", "watch")), Keyframe::wait(1.6f)},
                        rest);
    }
    if (id == "watch.box")
    {
        const CanvasRect box = aroundText(geometry);
        return Timeline({Keyframe::move(box.min, 1.2f), Keyframe::drag(box.min, box.max, 2.0f),
                         Keyframe::emit(demoEvent("SubtitleBoxDrawn")), Keyframe::wait(2.0f)},
                        rest);
    }
    if (id == "watch.point")
    {
        const auto strip = geometry.parts.find("strip");
        if (strip == geometry.parts.end())
        {
            return Timeline({Keyframe::wait(1.0f)}, rest);
        }
        // The line's first word sits at its left, on its first row.
        const CanvasRect &at = strip->second;
        const CanvasPoint word{at.min.x + (at.max.x - at.min.x) * 0.12f, at.min.y + (at.max.y - at.min.y) * 0.35f};
        return Timeline({Keyframe::move(word, 1.6f), Keyframe::wait(2.2f)}, rest);
    }
    // The card chapter: each one points at the part of the real card it is
    // about, where the card's drawing said that part is.
    const auto part = [&geometry](const char *name) -> const CanvasRect *
    {
        const auto it = geometry.parts.find(name);
        return it == geometry.parts.end() ? nullptr : &it->second;
    };
    const auto pointAt = [&rest](const CanvasRect *target, std::string_view event, bool click)
    {
        if (target == nullptr)
        {
            return Timeline({Keyframe::wait(1.0f)}, rest);
        }
        std::vector<Keyframe> keys{Keyframe::move(target->centre(), 1.6f), Keyframe::wait(0.4f)};
        if (click)
        {
            keys.push_back(Keyframe::press());
            keys.push_back(Keyframe::wait(0.15f));
            keys.push_back(Keyframe::release());
        }
        keys.push_back(Keyframe::emit(std::string(event)));
        keys.push_back(Keyframe::wait(2.6f));
        return Timeline(std::move(keys), rest);
    };
    if (id == "everything.tray")
    {
        return pointAt(part("tray.icon"), demoEvent("TrayIconClicked"), true);
    }
    if (id == "everything.search")
    {
        return pointAt(part("search.field"), demoEvent("SearchTyped", "yomu"), true);
    }
    if (id == "everything.settings")
    {
        return pointAt(part("tray.settings"), demoEvent("SettingsOpened"), true);
    }
    if (id == "everything.theme")
    {
        return pointAt(part("settings.theme"), demoEvent("SettingsThemeSwitched"), true);
    }
    if (id == "card.pitch")
    {
        return pointAt(part("pitch"), demoEvent("PitchPointed"), false);
    }
    if (id == "card.kanji")
    {
        return pointAt(part("tab.kanji"), demoEvent("KanjiPageOpened"), true);
    }
    if (id == "card.strokes")
    {
        return pointAt(part("strokes.0"), demoEvent("StrokesPointed"), false);
    }
    if (id == "card.examples")
    {
        return pointAt(part("tab.examples"), demoEvent("ExamplesOpened"), true);
    }
    if (id == "card.hear")
    {
        return pointAt(part("hear"), demoEvent("HearItClicked"), true);
    }
    return Timeline({}, rest);
}

} // namespace Tour
