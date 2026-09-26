/// @file events.cc
/// @brief The event queue (spec 026, data-model.md "Event").

#include "kaiwa/platform/events.hpp"

#include <deque>
#include <mutex>

namespace Kaiwa::Platform
{

namespace
{
struct Queue
{
    std::mutex mutex;
    std::deque<Event> events;
};

Queue &queue()
{
    static Queue q;
    return q;
}
} // namespace

void post(Event event)
{
    Queue &q = queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    q.events.push_back(std::move(event));
}

bool nextEvent(Event &out)
{
    Queue &q = queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    if (q.events.empty())
    {
        return false;
    }
    out = std::move(q.events.front());
    q.events.pop_front();
    return true;
}

std::size_t pendingEvents()
{
    Queue &q = queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    return q.events.size();
}

void clearEvents()
{
    Queue &q = queue();
    std::lock_guard<std::mutex> lock(q.mutex);
    q.events.clear();
}

} // namespace Kaiwa::Platform
