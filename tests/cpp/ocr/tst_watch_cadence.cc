/**
 * @file tst_watch_cadence.cc
 * @brief When Watch looks again: a full interval, or sooner for a confirming look.
 */

#include <gtest/gtest.h>

#include "watch_cadence.hh"

using namespace KaiwaUI::Watch;

TEST(WatchCadence, ALookWaitsAFullIntervalWhenNothingIsPending)
{
    EXPECT_DOUBLE_EQ(lookDelay(0.4, false), 0.4);
    EXPECT_DOUBLE_EQ(lookDelay(0.1, false), 0.1);
}

TEST(WatchCadence, ADifferentTextWaitingForConfirmationIsLookedAtSoon)
{
    EXPECT_DOUBLE_EQ(lookDelay(0.4, true), kConfirmLookSeconds);
}

TEST(WatchCadence, ASoonerLookNeverWaitsLongerThanTheIntervalItself)
{
    EXPECT_DOUBLE_EQ(lookDelay(0.05, true), 0.05);
    EXPECT_DOUBLE_EQ(lookDelay(kConfirmLookSeconds, true), kConfirmLookSeconds);
}
