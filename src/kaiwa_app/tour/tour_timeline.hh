/**
 * @file tour_timeline.hh
 * @brief A step's demonstration as keyframes (spec 031, research R4). Pure:
 *        no window, no clock of its own.
 *
 * A demonstration is what the pretend pointer and keyboard do while the
 * learner watches: move here, press, drag a box, hold the shortcut, say
 * that the box was drawn. The timeline answers one question - at time t,
 * where is the pointer, is it pressed, which shortcut is held, and which
 * events have happened - so the window draws it and the tests check it
 * without anything ticking.
 *
 * Positions are on the tour's virtual canvas (1280 x 800 [H]); the window
 * scales them, never the timeline.
 */

#pragma once

#include <string>
#include <vector>

namespace Tour
{

struct CanvasPoint
{
    float x = 0.0f;
    float y = 0.0f;

    bool operator==(const CanvasPoint &) const = default;
};

enum class Easing
{
    Linear,
    /// Slow at both ends, as a hand moves a mouse.
    InOut,
};

/// One thing the demonstration does. Durations are in seconds.
struct Keyframe
{
    enum class Kind
    {
        /// The pointer travels to `to`.
        Move,
        Press,
        Release,
        /// Press at `from`, travel to `to`, release.
        Drag,
        /// The shortcut bound to `setting` (hotkeys.capture) is held.
        Chord,
        /// `event` happens, at this instant.
        Emit,
        /// Nothing, for a while.
        Wait,
    };

    Kind kind = Kind::Wait;
    CanvasPoint from;
    CanvasPoint to;
    float duration = 0.0f;
    Easing easing = Easing::InOut;
    std::string setting;
    std::string event;

    static Keyframe move(CanvasPoint to, float duration, Easing easing = Easing::InOut);
    static Keyframe press();
    static Keyframe release();
    static Keyframe drag(CanvasPoint from, CanvasPoint to, float duration);
    static Keyframe chord(std::string setting, float duration);
    static Keyframe emit(std::string event);
    static Keyframe wait(float duration);
};

/// The demonstration at one instant.
struct Frame
{
    CanvasPoint pointer;
    bool pressed = false;
    /// The setting whose shortcut is held now; empty when none is.
    std::string chord;
    /// Every Emit reached by this instant, in order.
    std::vector<std::string> events;
    /// The demonstration has played to its end.
    bool finished = false;
};

class Timeline
{
  public:
    /// @p start is where the pointer rests before the first keyframe.
    explicit Timeline(std::vector<Keyframe> keyframes, CanvasPoint start = {});

    /// The demonstration at @p seconds from its start. Before 0 it is the
    /// start; past the end it is the end, finished.
    Frame at(float seconds) const;

    /// The sum of the keyframes' durations.
    float length() const;

    const std::vector<Keyframe> &keyframes() const
    {
        return keyframes_;
    }

  private:
    std::vector<Keyframe> keyframes_;
    CanvasPoint start_;
};

} // namespace Tour
