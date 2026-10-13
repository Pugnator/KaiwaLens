/**
 * @file tst_hearing_audio.cc
 * @brief What hearing hands on (spec 065): the systems' float sound becomes
 * mono 16-bit, on every system.
 */

#include <gtest/gtest.h>

#include <limits>

#include "common/hearing_audio.hh"

using namespace Kaiwa::Platform::Hearing::Audio;

TEST(HearingAudio, SamplesScaleToTheEndsOfSixteenBits)
{
    EXPECT_EQ(toPcm16(0.0f), 0);
    EXPECT_EQ(toPcm16(1.0f), 32767);
    EXPECT_EQ(toPcm16(-1.0f), -32768);
    EXPECT_EQ(toPcm16(0.5f), 16384);
}

TEST(HearingAudio, LoudSamplesAreClippedNotWrapped)
{
    EXPECT_EQ(toPcm16(3.0f), 32767);
    EXPECT_EQ(toPcm16(-3.0f), -32768);
}

TEST(HearingAudio, NotANumberIsSilence)
{
    EXPECT_EQ(toPcm16(std::numeric_limits<float>::quiet_NaN()), 0);
}

TEST(HearingAudio, InterleavedChannelsAreAveraged)
{
    const float stereo[] = {1.0f, -1.0f, 0.5f, 0.5f, 1.0f, 1.0f};
    const auto mono = mixInterleaved(stereo, 3, 2);
    ASSERT_EQ(mono.size(), 3u);
    EXPECT_EQ(mono[0], 0); // one side cancels the other
    EXPECT_EQ(mono[1], 16384);
    EXPECT_EQ(mono[2], 32767);
}

TEST(HearingAudio, OneChannelPassesThrough)
{
    const float one[] = {0.25f, -0.25f};
    const auto mono = mixInterleaved(one, 2, 1);
    ASSERT_EQ(mono.size(), 2u);
    EXPECT_EQ(mono[0], toPcm16(0.25f));
    EXPECT_EQ(mono[1], toPcm16(-0.25f));
}

TEST(HearingAudio, PlanarChannelsAreAveragedLikeInterleavedOnes)
{
    const float left[] = {1.0f, 0.5f};
    const float right[] = {-1.0f, 0.5f};
    const float *planes[] = {left, right};
    const auto planar = mixPlanar(planes, 2, 2);
    const float interleaved[] = {1.0f, -1.0f, 0.5f, 0.5f};
    EXPECT_EQ(planar, mixInterleaved(interleaved, 2, 2));
}

TEST(HearingAudio, NothingToMixGivesSilenceOfTheRightLength)
{
    EXPECT_EQ(mixInterleaved(nullptr, 4, 2), std::vector<std::int16_t>(4, 0));
    EXPECT_EQ(mixInterleaved(nullptr, 4, 0), std::vector<std::int16_t>(4, 0));
    EXPECT_EQ(mixPlanar(nullptr, 3, 2), std::vector<std::int16_t>(3, 0));
}
