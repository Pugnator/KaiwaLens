#include "watch_stability.hh"
#include "metrics/profiler.hh"
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>
#include <string>

namespace KaiwaUI::Watch
{
bool sameLine(const std::string &a, const std::string &b)
{
    auto points = [](const std::string &s)
    {
        std::vector<std::string> out;
        for (std::size_t i = 0; i < s.size();)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            const std::size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            out.push_back(s.substr(i, len));
            i += len;
        }
        return out;
    };
    const auto pa = points(a);
    auto rest = points(b);
    const std::size_t longer = std::max(pa.size(), rest.size());
    if (longer == 0)
    {
        return true;
    }
    std::size_t common = 0;
    for (const std::string &p : pa)
    {
        const auto it = std::find(rest.begin(), rest.end(), p);
        if (it != rest.end())
        {
            rest.erase(it);
            ++common;
        }
    }
    return static_cast<double>(common) >= 0.7 * static_cast<double>(longer);
}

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
                    // Each side on its own: a read whose width wobbles by a few
                    // pixels must not drag the position along with it (the
                    // readings would drift while the subtitle stands still).
                    auto ease = [&](float from, float to)
                    {
                        return policy.smoothing > 0 && std::abs(to - from) <= policy.deadband
                                   ? from
                                   : from + (to - from) * alpha;
                    };
                    target.box.x = ease(old.box.x, target.box.x);
                    target.box.y = ease(old.box.y, target.box.y);
                    target.box.w = ease(old.box.w, target.box.w);
                    target.box.h = ease(old.box.h, target.box.h);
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
        // The same subtitle read again with a glyph different: its size is the
        // size already shown, not the new read's, which moves with the picture
        // behind it (the readings would pulse).
        if (accepted_.glyphSize > 0 && !accepted_.text.empty() && sameLine(accepted_.text, candidate_.text))
        {
            candidate_.glyphSize = accepted_.glyphSize;
        }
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
