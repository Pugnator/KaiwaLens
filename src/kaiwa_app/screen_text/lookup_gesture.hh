/// @file lookup_gesture.hh
/// @brief The held key over a word (spec 067 D3, contracts/lookup-input.md):
/// when the lookup fires.
///
/// A card must not flicker past while the pointer crosses text, so the key
/// has to be held and the pointer to rest on one character for a moment. One
/// lookup per rest: moving to another character, or letting the key go,
/// arms it again.
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

namespace Kaiwa::ScreenText
{

class LookupGesture
{
  public:
    using Clock = std::chrono::steady_clock;

    /// How long the pointer rests on a character before the lookup fires [H].
    static constexpr std::chrono::milliseconds kRest{150};

    /// With no key held (spec 068 D3): a longer rest, so a card does not open
    /// while the eye reads and the hand rests on the mouse [H] (research R4).
    static constexpr std::chrono::milliseconds kHoverRest{500};

    /// The character under the pointer: a line and a place in it.
    struct Target
    {
        uint64_t lineId = 0;
        uint32_t byteOffset = 0;
        bool operator==(const Target &) const = default;
    };

    /// Called each poll (about 30 times a second). True when a lookup should
    /// fire now. @p target is nothing when the pointer is not over a line of
    /// current text. @p armed: the lookup key is held, or hovering alone may
    /// fire (spec 068 D3); @p rest is how long the pointer must rest.
    bool update(bool armed, std::optional<Target> target, Clock::time_point now,
                std::chrono::milliseconds rest = kRest);

  private:
    std::optional<Target> m_target;
    Clock::time_point m_since{};
    bool m_fired = false;
};

} // namespace Kaiwa::ScreenText
