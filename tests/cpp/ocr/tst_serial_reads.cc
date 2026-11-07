#include <gtest/gtest.h>
#include "kaiwa_bench/serial_reads.hh"

#include <cmath>

TEST(SerialReads, SlowInferenceSerializesAndKeepsOnlyTheLatestPendingFrame)
{
    Kaiwa::Bench::SerialReads reads(0.25);
    reads.submit(0, 0.0);
    reads.submit(1, 0.1);
    reads.submit(2, 0.2);
    EXPECT_DOUBLE_EQ(reads.nextCompletion(), 0.25);
    const auto first = reads.complete();
    EXPECT_EQ(first.frame, 0u);
    EXPECT_DOUBLE_EQ(first.captured, 0.0);
    EXPECT_DOUBLE_EQ(reads.nextCompletion(), 0.5);
    const auto next = reads.complete();
    EXPECT_EQ(next.frame, 2u); // frame 1 was replaced, not decoded concurrently
    EXPECT_DOUBLE_EQ(next.captured, 0.2);
    EXPECT_DOUBLE_EQ(next.completed, 0.5);
    EXPECT_TRUE(std::isinf(reads.nextCompletion()));
}

TEST(SerialReads, IdleTimeDoesNotBecomeQueueDelay)
{
    Kaiwa::Bench::SerialReads reads(0.05);
    reads.submit(0, 0.0);
    reads.complete();
    reads.submit(1, 1.0);
    EXPECT_DOUBLE_EQ(reads.nextCompletion(), 1.05);
}
