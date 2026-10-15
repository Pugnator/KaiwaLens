#include "watch_stability.hh"
#include "metrics/profiler.hh"
#include <algorithm>
#include <cmath>
#include <utility>

namespace KaiwaUI::Watch
{
bool Stability::observe(Observation next, double now, const StabilityPolicy &policy)
{
    RECORD_CALL();
    if (next.text.empty())
    {
        missing_ = true;
    }
    if (!initialized_)
    {
        initialized_ = true;
        unconfirmedSince_ = now;
    }
    if (next.text != accepted_.text && policy.confirmations <= 1 && policy.holdSeconds <= 0)
    {
        accepted_ = std::move(next);
        missing_ = accepted_.text.empty();
        initialized_ = true;
        confirmations_ = 0;
        unconfirmedSince_ = now;
        return true;
    }
    if (next.text == accepted_.text)
    {
        missing_ = next.text.empty();
        confirmations_ = 0;
        unconfirmedSince_ = now;
        if (next.sourceLines.size() == accepted_.sourceLines.size())
        {
            const float alpha = 1.0f - std::clamp(policy.smoothing, 0.0f, 0.99f);
            for (std::size_t i = 0; i < next.sourceLines.size(); ++i)
            {
                auto &target = next.sourceLines[i];
                const auto &old = accepted_.sourceLines[i];
                if (target.beginCp != old.beginCp || target.endCp != old.endCp || target.vertical != old.vertical)
                {
                    continue;
                }
                const float jump = std::max({std::abs(target.box.x - old.box.x), std::abs(target.box.y - old.box.y),
                                             std::abs(target.box.w - old.box.w), std::abs(target.box.h - old.box.h)});
                const float extent = old.vertical ? old.box.w : old.box.h;
                if (policy.smoothing > 0 && jump <= policy.deadband)
                {
                    target.box = old.box;
                }
                else if (jump <= extent * 2.0f)
                {
                    target.box.x = old.box.x + (target.box.x - old.box.x) * alpha;
                    target.box.y = old.box.y + (target.box.y - old.box.y) * alpha;
                    target.box.w = old.box.w + (target.box.w - old.box.w) * alpha;
                    target.box.h = old.box.h + (target.box.h - old.box.h) * alpha;
                }
            }
        }
        next.glyphSize = accepted_.glyphSize > 0 ? accepted_.glyphSize : next.glyphSize;
        accepted_ = std::move(next);
        return false;
    }
    if (policy.showFirstAtOnce && accepted_.text.empty() && !next.text.empty())
    {
        accepted_ = std::move(next);
        missing_ = false;
        confirmations_ = 0;
        unconfirmedSince_ = now;
        return true;
    }
    if (confirmations_ == 0)
    {
        unconfirmedSince_ = now;
    }
    if (confirmations_ == 0 || next.text != candidate_.text)
    {
        candidateSince_ = now;
        confirmations_ = 0;
    }
    candidate_ = std::move(next);
    ++confirmations_;
    const double hold =
        candidate_.text.empty() ? std::max(policy.holdSeconds, policy.blankSeconds) : policy.holdSeconds;
    if (confirmations_ >= std::max(1, policy.confirmations) && now - candidateSince_ >= hold)
    {
        accepted_ = std::move(candidate_);
        missing_ = accepted_.text.empty();
        confirmations_ = 0;
        unconfirmedSince_ = now;
        return true;
    }
    return false;
}
bool Stability::missing() const
{
    return missing_;
}

bool Stability::pending() const
{
    return confirmations_ > 0;
}
bool Stability::stale(double now, double lifetime) const
{
    return initialized_ && !accepted_.text.empty() && lifetime > 0 && now - unconfirmedSince_ > lifetime && pending();
}
const Observation &Stability::current() const
{
    return accepted_;
}
void Stability::reset()
{
    *this = {};
}
} // namespace KaiwaUI::Watch
