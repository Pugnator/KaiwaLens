/**
 * @file tour_timeline.cc
 * @brief A step's demonstration as keyframes (spec 031). See the header.
 */

#include "tour_timeline.hh"

#include <algorithm>
#include <utility>

namespace Tour
{

Keyframe Keyframe::move(CanvasPoint to, float duration, Easing easing)
{
    Keyframe k;
    k.kind = Kind::Move;
    k.to = to;
    k.duration = duration;
    k.easing = easing;
    return k;
}

Keyframe Keyframe::press()
{
    Keyframe k;
    k.kind = Kind::Press;
    return k;
}

Keyframe Keyframe::release()
{
    Keyframe k;
    k.kind = Kind::Release;
    return k;
}

Keyframe Keyframe::drag(CanvasPoint from, CanvasPoint to, float duration)
{
    Keyframe k;
    k.kind = Kind::Drag;
    k.from = from;
    k.to = to;
    k.duration = duration;
    return k;
}

Keyframe Keyframe::chord(std::string setting, float duration)
{
    Keyframe k;
    k.kind = Kind::Chord;
    k.setting = std::move(setting);
    k.duration = duration;
    return k;
}

Keyframe Keyframe::emit(std::string event)
{
    Keyframe k;
    k.kind = Kind::Emit;
    k.event = std::move(event);
    return k;
}

Keyframe Keyframe::wait(float duration)
{
    Keyframe k;
    k.kind = Kind::Wait;
    k.duration = duration;
    return k;
}

namespace
{
float ease(Easing easing, float t)
{
    t = std::clamp(t, 0.0f, 1.0f);
    if (easing == Easing::Linear)
    {
        return t;
    }
    // Smoothstep: a hand starts and stops gently.
    return t * t * (3.0f - 2.0f * t);
}

CanvasPoint lerp(CanvasPoint a, CanvasPoint b, float t)
{
    return {a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t};
}
} // namespace

Timeline::Timeline(std::vector<Keyframe> keyframes, CanvasPoint start) : keyframes_(std::move(keyframes)), start_(start)
{
    for (Keyframe &k : keyframes_)
    {
        k.duration = std::max(k.duration, 0.0f);
    }
}

float Timeline::length() const
{
    float total = 0.0f;
    for (const Keyframe &k : keyframes_)
    {
        total += k.duration;
    }
    return total;
}

Frame Timeline::at(float seconds) const
{
    Frame frame;
    frame.pointer = start_;
    float begin = 0.0f;
    for (const Keyframe &k : keyframes_)
    {
        const float end = begin + k.duration;
        // A keyframe is reached at its start: an instant one (Press, Emit)
        // at exactly t, and a timed one from its first moment.
        if (seconds < begin)
        {
            return frame;
        }
        const bool inside = seconds < end;
        const float t = k.duration > 0.0f ? (seconds - begin) / k.duration : 1.0f;
        switch (k.kind)
        {
        case Keyframe::Kind::Move:
            frame.pointer = inside ? lerp(frame.pointer, k.to, ease(k.easing, t)) : k.to;
            break;
        case Keyframe::Kind::Press:
            frame.pressed = true;
            break;
        case Keyframe::Kind::Release:
            frame.pressed = false;
            break;
        case Keyframe::Kind::Drag:
            frame.pointer = inside ? lerp(k.from, k.to, ease(Easing::Linear, t)) : k.to;
            frame.pressed = inside;
            break;
        case Keyframe::Kind::Chord:
            frame.chord = inside ? k.setting : std::string();
            break;
        case Keyframe::Kind::Emit:
            frame.events.push_back(k.event);
            break;
        case Keyframe::Kind::Wait:
            break;
        }
        if (inside)
        {
            return frame;
        }
        begin = end;
    }
    frame.finished = true;
    return frame;
}

} // namespace Tour
