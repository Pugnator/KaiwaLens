/**
 * @file tst_events.cc
 * @brief The platform's event queue (spec 026 T008).
 *
 * Every operating-system signal reaches the application through this one
 * queue - the hotkey thread, the tray, the command channel, D-Bus on Linux -
 * so it must keep order, lose nothing across threads, and hand a quit over
 * only after what came before it.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/events.hh"

#include <atomic>
#include <set>
#include <thread>
#include <vector>

using namespace Kaiwa::Platform;

namespace
{
struct Clean : ::testing::Test
{
    void SetUp() override
    {
        clearEvents();
    }
    void TearDown() override //-V524
    {
        clearEvents();
    }
};
} // namespace

TEST_F(Clean, EventsComeOutInTheOrderTheyWentIn)
{
    post(HotkeyPressed{1, HotkeySource::Win32});
    post(TrayCommand{7});
    post(InstanceCommand{"capture", {}});
    ASSERT_EQ(pendingEvents(), 3u);

    Event e;
    ASSERT_TRUE(nextEvent(e));
    ASSERT_TRUE(std::holds_alternative<HotkeyPressed>(e));
    EXPECT_EQ(std::get<HotkeyPressed>(e).id, 1);
    ASSERT_TRUE(nextEvent(e));
    ASSERT_TRUE(std::holds_alternative<TrayCommand>(e));
    EXPECT_EQ(std::get<TrayCommand>(e).item, 7);
    ASSERT_TRUE(nextEvent(e));
    ASSERT_TRUE(std::holds_alternative<InstanceCommand>(e));
    EXPECT_EQ(std::get<InstanceCommand>(e).command, "capture");
    EXPECT_FALSE(nextEvent(e)) << "an empty queue says so rather than inventing an event";
}

TEST_F(Clean, NothingIsLostAcrossThreads)
{
    // Four producers post while this thread drains, as the render loop
    // drains while the hotkey thread and the D-Bus dispatch post.
    constexpr int32_t kThreads = 4;
    constexpr int32_t kEach = 250;
    std::atomic<int32_t> finished{0};
    std::vector<std::thread> producers;
    for (int32_t t = 0; t < kThreads; ++t)
    {
        producers.emplace_back(
            [t, &finished]
            {
                for (int32_t i = 0; i < kEach; ++i)
                {
                    post(HotkeyPressed{t * kEach + i, HotkeySource::Grab});
                }
                ++finished;
            });
    }
    std::set<int32_t> seen;
    std::vector<int32_t> lastFromThread(kThreads, -1);
    bool inOrder = true;
    Event e;
    while (finished.load() < kThreads || pendingEvents() > 0)
    {
        while (nextEvent(e))
        {
            const int32_t id = std::get<HotkeyPressed>(e).id;
            seen.insert(id);
            const auto thread = static_cast<std::size_t>(id / kEach);
            inOrder = inOrder && id > lastFromThread[thread];
            lastFromThread[thread] = id;
        }
        std::this_thread::yield();
    }
    for (auto &p : producers)
    {
        p.join();
    }
    EXPECT_EQ(seen.size(), static_cast<std::size_t>(kThreads * kEach)) << "1,000 posted from 4 threads";
    EXPECT_TRUE(inOrder) << "each thread's events keep their own order";
}

TEST_F(Clean, AQuitComesAfterWhatWasPostedBeforeIt)
{
    post(TrayCommand{3});
    post(QuitRequested{});
    post(TrayCommand{4}); // arrives, but after the quit: the loop decides what to do with it

    Event e;
    ASSERT_TRUE(nextEvent(e));
    EXPECT_TRUE(std::holds_alternative<TrayCommand>(e));
    ASSERT_TRUE(nextEvent(e));
    EXPECT_TRUE(std::holds_alternative<QuitRequested>(e));
    ASSERT_TRUE(nextEvent(e));
    EXPECT_TRUE(std::holds_alternative<TrayCommand>(e));
}

TEST_F(Clean, AServiceStateCarriesTheSystemsReason)
{
    post(ServiceStateChanged{"ScreenCapture", ServiceState::Refused, "The request was cancelled by the user"});
    Event e;
    ASSERT_TRUE(nextEvent(e));
    const auto &s = std::get<ServiceStateChanged>(e);
    EXPECT_EQ(s.service, "ScreenCapture");
    EXPECT_EQ(s.state, ServiceState::Refused);
    EXPECT_EQ(s.reason, "The request was cancelled by the user");
}
