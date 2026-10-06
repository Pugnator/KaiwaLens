/**
 * @file ui_tasks.cc
 * @brief The UI's background threads, and the UI thread's inbox.
 */

#include "ui_tasks.hh"

#include "logger/log.hpp"
#include "settings/manager.hh"

#include <array>
#include <condition_variable>
#include <deque>
#include <exception>
#include <mutex>
#include <thread>
#include <vector>

namespace KaiwaUI::Tasks
{
namespace
{
struct Worker
{
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> work;
    bool stopping = false;
    std::thread thread;
};

struct State
{
    std::array<Worker, 2> lanes;

    std::mutex inboxMutex;
    std::vector<std::function<void()>> inbox;
};

// Never destroyed: a post() from a thread finishing during static teardown
// must still find it.
State &state()
{
    static State *s = new State;
    return *s;
}

void loop(Worker &w)
{
    for (;;)
    {
        std::function<void()> next;
        {
            std::unique_lock lock(w.mutex);
            w.wake.wait(lock, [&w] { return w.stopping || !w.work.empty(); });
            // Stopping finishes what was asked first: a settings save must
            // reach the disk.
            if (w.work.empty())
            {
                return;
            }
            next = std::move(w.work.front());
            w.work.pop_front();
        }
        // One task that throws is that task's missing answer, not the end
        // of the thread every later press needs.
        try
        {
            next();
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("UI task failed: {}\n", e.what());
        }
    }
}
} // namespace

void run(std::function<void()> work, Lane lane)
{
    Worker &w = state().lanes[static_cast<std::size_t>(lane)];
    {
        std::lock_guard lock(w.mutex);
        if (w.stopping)
        {
            return;
        }
        if (!w.thread.joinable())
        {
            w.thread = std::thread(loop, std::ref(w));
        }
        w.work.push_back(std::move(work));
    }
    w.wake.notify_one();
}

void post(std::function<void()> apply)
{
    State &s = state();
    std::lock_guard lock(s.inboxMutex);
    s.inbox.push_back(std::move(apply));
}

void drain()
{
    State &s = state();
    std::vector<std::function<void()>> ready;
    {
        std::lock_guard lock(s.inboxMutex);
        ready.swap(s.inbox);
    }
    for (auto &apply : ready)
    {
        apply();
    }
}

void saveSettings()
{
    run([] { Settings::SettingsManager::get().saveGuarded(); });
}

void shutdown()
{
    State &s = state();
    for (Worker &w : s.lanes)
    {
        {
            std::lock_guard lock(w.mutex);
            w.stopping = true;
        }
        w.wake.notify_one();
    }
    for (Worker &w : s.lanes)
    {
        if (w.thread.joinable())
        {
            w.thread.join();
        }
    }
    std::lock_guard lock(s.inboxMutex);
    s.inbox.clear();
}
} // namespace KaiwaUI::Tasks
