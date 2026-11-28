/// @file jobs.cc
/// @brief Spec 067, data-model Job rules.

#include "screen_text/jobs.hh"

#include <algorithm>

namespace Kaiwa::ScreenText
{

void JobQueue::addDamage(const std::vector<Rect> &changed, const TextCache &cache, const Rect &monitor,
                         Clock::time_point now, std::chrono::milliseconds still)
{
    for (const Rect &tile : changed)
    {
        // Whole lines, so a line cut by the change is read whole.
        Rect wanted = tile;
        for (const CacheLine &line : cache.all())
        {
            if (intersects(line.bounds, tile))
            {
                wanted = unite(wanted, line.bounds);
            }
        }
        wanted = clip(grow(wanted, kLineHeight), monitor);
        if (wanted.empty())
        {
            continue;
        }

        Job *into = nullptr;
        for (Job &job : m_jobs)
        {
            if (job.state == JobState::Waiting && job.reason == JobReason::Damage &&
                gap(job.rect, wanted) < kLineHeight)
            {
                into = &job;
                break;
            }
        }
        if (into != nullptr)
        {
            into->rect = unite(into->rect, wanted);
            into->dueAt = now + still;
        }
        else
        {
            add(wanted, JobReason::Damage, now + still);
        }
    }

    // Merging can make two waiting jobs touch: fold them until none do.
    bool merged = true;
    while (merged)
    {
        merged = false;
        for (std::size_t i = 0; i < m_jobs.size() && !merged; ++i)
        {
            for (std::size_t j = i + 1; j < m_jobs.size() && !merged; ++j)
            {
                Job &a = m_jobs[i];
                Job &b = m_jobs[j];
                if (a.state == JobState::Waiting && b.state == JobState::Waiting && a.reason == JobReason::Damage &&
                    b.reason == JobReason::Damage && gap(a.rect, b.rect) < kLineHeight)
                {
                    a.rect = unite(a.rect, b.rect);
                    a.dueAt = std::max(a.dueAt, b.dueAt);
                    m_jobs.erase(m_jobs.begin() + static_cast<std::ptrdiff_t>(j));
                    merged = true;
                }
            }
        }
    }
}

uint64_t JobQueue::add(const Rect &rect, JobReason reason, Clock::time_point dueAt)
{
    Job job;
    job.id = m_nextId++;
    job.rect = rect;
    job.reason = reason;
    job.dueAt = dueAt;
    m_jobs.push_back(job);
    return job.id;
}

std::optional<Job> JobQueue::take(Point pointer, Clock::time_point now, uint64_t frame)
{
    // Finished and dropped jobs have been seen by now.
    std::erase_if(m_jobs, [](const Job &j) { return j.state == JobState::Done || j.state == JobState::Dropped; });

    Job *best = nullptr;
    double bestDistance = 0.0;
    for (Job &job : m_jobs)
    {
        if (job.state != JobState::Waiting || job.dueAt > now)
        {
            continue;
        }
        const double d = distance(pointer, job.rect);
        const bool lookup = job.reason == JobReason::Lookup;
        const bool bestLookup = best != nullptr && best->reason == JobReason::Lookup;
        if (best == nullptr || (lookup && !bestLookup) || (lookup == bestLookup && d < bestDistance))
        {
            best = &job;
            bestDistance = d;
        }
    }
    if (best == nullptr)
    {
        return std::nullopt;
    }
    best->state = JobState::Reading;
    best->submittedFrame = frame;
    return *best;
}

int32_t JobQueue::noteChange(const Rect &changed, Clock::time_point now, std::chrono::milliseconds still)
{
    int32_t dropped = 0;
    std::vector<Rect> redo;
    for (Job &job : m_jobs)
    {
        if (!intersects(job.rect, changed) || job.reason == JobReason::Overlay)
        {
            continue;
        }
        if (job.state == JobState::Reading)
        {
            job.state = JobState::Dropped;
            redo.push_back(job.rect);
            ++dropped;
        }
        else if (job.state == JobState::Waiting)
        {
            job.dueAt = now + still; // still changing: wait for it to settle
        }
    }
    for (const Rect &rect : redo)
    {
        add(rect, JobReason::Damage, now + still);
    }
    return dropped;
}

bool JobQueue::finish(uint64_t id)
{
    for (Job &job : m_jobs)
    {
        if (job.id == id)
        {
            if (job.state == JobState::Dropped)
            {
                return false;
            }
            job.state = JobState::Done;
            return true;
        }
    }
    return false;
}

std::optional<Rect> JobQueue::regrow(uint64_t id, const Rect &box, const Rect &monitor)
{
    for (Job &job : m_jobs)
    {
        if (job.id != id)
        {
            continue;
        }
        if (job.grows >= kMaxGrows)
        {
            return std::nullopt;
        }
        Rect grown = job.rect;
        bool any = false;
        // A box touching a side of the job that is not a side of the monitor.
        if (box.x <= job.rect.x && job.rect.x > monitor.x)
        {
            const int32_t by = std::max(kLineHeight, box.width);
            grown = unite(grown, Rect{job.rect.x - by, job.rect.y, by, job.rect.height});
            any = true;
        }
        if (right(box) >= right(job.rect) && right(job.rect) < right(monitor))
        {
            grown = unite(grown, Rect{right(job.rect), job.rect.y, std::max(kLineHeight, box.width), job.rect.height});
            any = true;
        }
        if (box.y <= job.rect.y && job.rect.y > monitor.y)
        {
            const int32_t by = std::max(kLineHeight, box.height);
            grown = unite(grown, Rect{job.rect.x, job.rect.y - by, job.rect.width, by});
            any = true;
        }
        if (bottom(box) >= bottom(job.rect) && bottom(job.rect) < bottom(monitor))
        {
            grown = unite(grown, Rect{job.rect.x, bottom(job.rect), job.rect.width, std::max(kLineHeight, box.height)});
            any = true;
        }
        if (!any)
        {
            return std::nullopt;
        }
        grown = clip(grown, monitor);
        const int32_t grows = job.grows + 1;
        job.grows = kMaxGrows; // this read is followed once, by the read made here
        add(grown, JobReason::Damage, job.dueAt);
        m_jobs.back().grows = grows; // which may grow again, up to kMaxGrows
        return grown;
    }
    return std::nullopt;
}

int32_t JobQueue::withdrawWithin(const Rect &area)
{
    return static_cast<int32_t>(std::erase_if(
        m_jobs, [&](const Job &j)
        { return j.state == JobState::Waiting && j.reason == JobReason::Damage && intersects(j.rect, area); }));
}

const Job *JobQueue::find(uint64_t id) const
{
    for (const Job &job : m_jobs)
    {
        if (job.id == id)
        {
            return &job;
        }
    }
    return nullptr;
}

void JobQueue::clear()
{
    m_jobs.clear();
}

std::size_t JobQueue::waiting() const
{
    return static_cast<std::size_t>(
        std::count_if(m_jobs.begin(), m_jobs.end(), [](const Job &j) { return j.state == JobState::Waiting; }));
}

} // namespace Kaiwa::ScreenText
