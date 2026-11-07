#include <gtest/gtest.h>

#include "kaiwa_asr/decode_lane.hh"

#include <atomic>
#include <future>
#include <thread>

TEST(AsrDecodeLane, APartialWaitingForTheModelCannotDecodeAfterAFinalInvalidatesIt)
{
    KaiwaAsr::DecodeLane lane;
    auto running = lane.enter();
    const auto generation = lane.generation();
    std::promise<void> waiting;
    std::atomic<bool> decoded{false};
    std::thread partial(
        [&]
        {
            waiting.set_value();
            auto turn = lane.enter(generation);
            if (turn.owns_lock())
            {
                decoded = true;
            }
        });
    waiting.get_future().wait();
    lane.invalidate(); // the final is ready while an earlier decode still owns the model
    running.unlock();
    partial.join();
    EXPECT_FALSE(decoded.load());
    auto final = lane.enter();
    EXPECT_TRUE(final.owns_lock());
}

TEST(AsrDecodeLane, TheNextUtteranceCanDecodeAfterTheFinal)
{
    KaiwaAsr::DecodeLane lane;
    lane.invalidate();
    auto final = lane.enter();
    const auto next = lane.generation();
    std::promise<void> waiting;
    std::atomic<bool> decoded{false};
    std::thread partial(
        [&]
        {
            waiting.set_value();
            auto turn = lane.enter(next);
            decoded = turn.owns_lock();
        });
    waiting.get_future().wait();
    EXPECT_FALSE(decoded.load());
    final.unlock();
    partial.join();
    EXPECT_TRUE(decoded.load());
}
