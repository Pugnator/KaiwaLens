/// @file lookup_gesture.cc
/// @brief Spec 067 T024.

#include "screen_text/lookup_gesture.hh"

namespace Kaiwa::ScreenText
{

bool LookupGesture::update(bool armed, std::optional<Target> target, Clock::time_point now,
                           std::chrono::milliseconds rest)
{
    if (!armed || !target.has_value())
    {
        m_target.reset();
        m_fired = false;
        return false;
    }
    if (!m_target.has_value() || !(*m_target == *target))
    {
        m_target = target; // a new character: the rest starts again
        m_since = now;
        m_fired = false;
        return false;
    }
    if (!m_fired && now - m_since >= rest)
    {
        m_fired = true;
        return true;
    }
    return false;
}

} // namespace Kaiwa::ScreenText
