#include "watch_stability.hh"
#include <gtest/gtest.h>
#include <chrono>
#include <cstdio>
using namespace KaiwaUI::Watch;
namespace
{
Observation sample(const char *text, float x = 100)
{
    return {text, {{{x, 180, 400, 40}, 0, 4, false}}, 40};
}
void seed(Stability &filter, StabilityPolicy policy = {})
{
    EXPECT_FALSE(filter.observe(sample("good"), 0, policy));
    EXPECT_TRUE(filter.pending());
    EXPECT_TRUE(filter.observe(sample("good"), 0.4, policy));
}
} // namespace
TEST(WatchStability, JitterStaysStillAndRealMovementBlends)
{
    Stability filter;
    seed(filter);
    EXPECT_FALSE(filter.observe(sample("good", 101), 0.8, {}));
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 100);
    filter.observe(sample("good", 108), 1.2, {});
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 102);
    filter.observe(sample("good", 400), 1.6, {});
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 400);
}
TEST(WatchStability, SingleAnomalyNeverReplacesTextOrGeometry)
{
    Stability filter;
    seed(filter);
    EXPECT_FALSE(filter.observe(sample("miss", 250), 0.8, {}));
    EXPECT_EQ(filter.current().text, "good");
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 100);
    EXPECT_FALSE(filter.observe(sample("good"), 1.2, {}));
    EXPECT_FALSE(filter.pending());
    EXPECT_EQ(filter.current().text, "good");
}
TEST(WatchStability, ChangedAndStaticTextRequireTimeAndConfirmation)
{
    Stability filter;
    seed(filter);
    EXPECT_FALSE(filter.observe(sample("next", 220), 0.8, {}));
    EXPECT_TRUE(filter.pending()); // unchanged captures must continue through OCR
    EXPECT_FALSE(filter.observe(sample("next", 220), 0.9, {}));
    EXPECT_TRUE(filter.observe(sample("next", 220), 1.2, {}));
    EXPECT_EQ(filter.current().text, "next");
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 220);
    EXPECT_FALSE(filter.pending());
}
TEST(WatchStability, BlankHoldAndStaleFailuresDoNotLeaveGhosts)
{
    Stability filter;
    seed(filter);
    EXPECT_FALSE(filter.observe(sample(""), 0.8, {}));
    EXPECT_FALSE(filter.observe(sample(""), 1.2, {}));
    EXPECT_TRUE(filter.observe(sample(""), 1.6, {}));
    EXPECT_TRUE(filter.current().text.empty());
    filter.reset();
    seed(filter);
    filter.observe(sample("miss"), 1.0, {});
    filter.observe(sample("noise"), 2.0, {});
    EXPECT_FALSE(filter.stale(2.2, 2));
    EXPECT_TRUE(filter.stale(3.2, 2));
    filter.observe(sample("good"), 3.3, {});
    EXPECT_FALSE(filter.stale(3.4, 2));
    filter.observe(sample("miss"), 100, {});
    EXPECT_FALSE(filter.stale(100.1, 2));
    filter.observe(sample("good"), 100.4, {});
    EXPECT_FALSE(filter.stale(100.5, 2));
    filter.reset();
    EXPECT_FALSE(filter.pending());
    EXPECT_TRUE(filter.current().text.empty());
}
TEST(WatchStability, BlankHidesImmediatelyAndRecoversWithoutLosingStability)
{
    Stability filter;
    seed(filter);
    EXPECT_FALSE(filter.missing());
    EXPECT_FALSE(filter.observe(sample(""), 0.8, {}));
    EXPECT_TRUE(filter.missing());
    EXPECT_EQ(filter.current().text, "good");
    EXPECT_TRUE(filter.pending());
    EXPECT_FALSE(filter.observe(sample("good", 101), 1.2, {}));
    EXPECT_FALSE(filter.missing());
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 100);
    filter.observe(sample(""), 1.6, {});
    filter.observe(sample("next"), 2.0, {});
    EXPECT_TRUE(filter.missing()); // no old labels while a replacement is unconfirmed
    EXPECT_TRUE(filter.observe(sample("next"), 2.4, {}));
    EXPECT_FALSE(filter.missing());
    EXPECT_EQ(filter.current().text, "next");
    filter.reset();
    EXPECT_FALSE(filter.missing());
}

TEST(WatchStability, TextWhereNothingWasShownAppearsAtFirstSight)
{
    Stability filter;
    StabilityPolicy policy;
    policy.showFirstAtOnce = true;
    EXPECT_TRUE(filter.observe(sample("first"), 0, policy)); // nothing was shown: at once
    EXPECT_EQ(filter.current().text, "first");
    EXPECT_FALSE(filter.missing());
    // A replacement of what is shown still waits to be seen twice.
    EXPECT_FALSE(filter.observe(sample("second"), 0.3, policy));
    EXPECT_EQ(filter.current().text, "first");
    EXPECT_TRUE(filter.observe(sample("second"), 0.6, policy));
    // After the line has gone (a blank, held long enough), the next appears at once.
    EXPECT_FALSE(filter.observe(sample(""), 1.0, policy));
    EXPECT_FALSE(filter.observe(sample(""), 1.3, policy));
    EXPECT_TRUE(filter.observe(sample(""), 1.7, policy));
    EXPECT_TRUE(filter.observe(sample("third"), 2.0, policy));
    EXPECT_EQ(filter.current().text, "third");
}

TEST(WatchStability, DisabledFilteringIsImmediate)
{
    Stability filter;
    StabilityPolicy policy;
    policy.confirmations = 1;
    policy.holdSeconds = 0;
    policy.smoothing = 0;
    EXPECT_TRUE(filter.observe(sample("first"), 0, policy));
    EXPECT_FALSE(filter.observe(sample("first", 101), 0.1, policy));
    EXPECT_FLOAT_EQ(filter.current().sourceLines[0].box.x, 101);
    EXPECT_TRUE(filter.observe(sample("second"), 0.2, policy));
    EXPECT_EQ(filter.current().text, "second");
}
TEST(WatchStability, ReplayCostAndConfirmationDelay)
{
    Stability filter;
    seed(filter);
    constexpr int observations = 10000;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < observations; ++i)
    {
        filter.observe(sample("good", 100 + static_cast<float>(i % 3)), 0.8 + i * 0.4, {});
    }
    const double micros =
        std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start).count() / observations;
    std::printf("Watch replay: %d observations, %.3f us/observation; confirmation at 400 ms with 400 ms sampling.\n",
                observations, micros);
    EXPECT_EQ(filter.current().text, "good");
    EXPECT_FALSE(filter.pending());
}
