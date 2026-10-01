/**
 * @file tour_demos.hh
 * @brief Each step's demonstration (spec 031 T022): what the pretend pointer
 *        and keyboard do, as a timeline. Pure: no window.
 *
 * Where the pointer goes depends on where the pretend screen put things -
 * the page's text, the popups' words - which only the drawing knows. So a
 * demonstration is built from the scene's geometry once the scene has been
 * drawn, in canvas coordinates (1280 x 800 [H]).
 */

#pragma once

#include "tour/tour_timeline.hh"

#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace Tour
{

inline constexpr float kCanvasWidth = 1280.0f; // [H]
inline constexpr float kCanvasHeight = 800.0f; // [H]

struct CanvasRect
{
    CanvasPoint min;
    CanvasPoint max;

    CanvasPoint centre() const
    {
        return {(min.x + max.x) * 0.5f, (min.y + max.y) * 0.5f};
    }
    bool contains(CanvasPoint p) const
    {
        return p.x >= min.x && p.x <= max.x && p.y >= min.y && p.y <= max.y;
    }
    bool intersects(const CanvasRect &other) const
    {
        return min.x <= other.max.x && other.min.x <= max.x && min.y <= other.max.y && other.min.y <= max.y;
    }
};

/// Where the drawn scene put what a demonstration points at.
struct SceneGeometry
{
    /// The scene has been drawn at least once: the rest is known.
    bool known = false;
    /// The page's Japanese text, one rectangle per line.
    std::vector<CanvasRect> textLines;
    /// The popups' words that are words: the mock word and where it is.
    struct Spot
    {
        std::string word;
        CanvasRect at;
    };
    std::vector<Spot> words;
    /// The pretend card's parts as its drawing reported them ("pitch",
    /// "tab.kanji", "hear", "strokes.0"; card_body's Sink::placed).
    std::map<std::string, CanvasRect> parts;
    /// Where the pointer rests, away from everything.
    CanvasPoint rest{kCanvasWidth * 0.5f, kCanvasHeight * 0.92f};
};

/// An event a demonstration reaches: `Name` or `Name:detail`, as
/// tour_window.cc reads it ("ShortcutPressed:capture", "WordPointed:nihon").
std::string demoEvent(std::string_view name, std::string_view detail = {});

/// The demonstration called @p id over @p geometry; empty for an unknown id.
Timeline demoFor(std::string_view id, const SceneGeometry &geometry);

} // namespace Tour
