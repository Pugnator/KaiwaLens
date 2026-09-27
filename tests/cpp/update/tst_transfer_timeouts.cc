/**
 * @file tst_transfer_timeouts.cc
 * @brief The transfer-time rule (dicts/transfer_timeouts.hpp): nothing that
 * is still moving is stopped by a clock.
 */
#include <gtest/gtest.h>

#include "dicts/transfer_timeouts.hpp"

TEST(TransferTimeouts, ADownloadHasNoOverallLimit)
{
    // 0.40.32 -> 0.40.39 on a slow line: "Download failed: Timeout was
    // reached". A download that keeps arriving must be allowed to finish.
    constexpr auto t = Transfer::timeoutsFor(Transfer::Kind::Download);
    EXPECT_EQ(t.totalSeconds, 0);
}

TEST(TransferTimeouts, ADownloadFailsOnlyWhenNothingArrivesForMinutes)
{
    constexpr auto t = Transfer::timeoutsFor(Transfer::Kind::Download);
    EXPECT_GE(t.stallSeconds, 120) << "a phone hotspot drops out for more than a minute";
    EXPECT_LE(t.stallBytesPerSecond, 1) << "slow is not stalled: only nothing at all is";
}

TEST(TransferTimeouts, ARequestIsBoundedButPatient)
{
    constexpr auto t = Transfer::timeoutsFor(Transfer::Kind::Request);
    EXPECT_GT(t.totalSeconds, 0) << "a manifest is small; a request that never ends is a fault";
    EXPECT_GE(t.totalSeconds, 60) << "the update check used to allow 8 s in all";
}

TEST(TransferTimeouts, ConnectingMayTakeAMinute)
{
    EXPECT_GE(Transfer::timeoutsFor(Transfer::Kind::Request).connectSeconds, 60);
    EXPECT_GE(Transfer::timeoutsFor(Transfer::Kind::Download).connectSeconds, 60);
}
