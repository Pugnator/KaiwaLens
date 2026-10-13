/**
 * @file tst_hearing_audio.cc
 * @brief What hearing hands on (spec 065): the systems' float sound becomes
 * mono 16-bit, on every system.
 */

#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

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

// Windows hands over 48 kHz when it will not convert itself (spec 065 W3):
// a third of the samples, the same level, and packets that join cleanly.
TEST(HearingAudio, ResamplingFortyEightToSixteenKeepsEveryThirdSample)
{
    std::vector<std::int16_t> ramp(48);
    for (std::size_t i = 0; i < ramp.size(); ++i)
    {
        ramp[i] = static_cast<std::int16_t>(i * 100);
    }
    Resampler resampler(48000, 16000);
    const auto out = resampler.feed(ramp.data(), ramp.size());
    ASSERT_EQ(out.size(), 16u);
    for (std::size_t i = 0; i < out.size(); ++i)
    {
        EXPECT_EQ(out[i], ramp[i * 3]);
    }
}

TEST(HearingAudio, ResamplingKeepsASteadyLevelSteady)
{
    const std::vector<std::int16_t> level(441, 1234);
    Resampler resampler(44100, 16000);
    for (const auto sample : resampler.feed(level.data(), level.size()))
    {
        EXPECT_EQ(sample, 1234);
    }
}

TEST(HearingAudio, PacketsJoinAsIfTheyWereOneStream)
{
    std::vector<std::int16_t> wave(4410);
    for (std::size_t i = 0; i < wave.size(); ++i)
    {
        wave[i] = static_cast<std::int16_t>(std::lround(8000.0 * std::sin(static_cast<double>(i) * 0.05)));
    }
    Resampler whole(44100, 16000);
    const auto once = whole.feed(wave.data(), wave.size());
    Resampler pieces(44100, 16000);
    std::vector<std::int16_t> joined;
    for (std::size_t at = 0, size = 1; at < wave.size(); at += size, size = size % 97 + 13)
    {
        const std::size_t n = std::min(size, wave.size() - at);
        const auto part = pieces.feed(wave.data() + at, n);
        joined.insert(joined.end(), part.begin(), part.end());
    }
    // The same samples, to within rounding: the place between samples is
    // carried by subtraction across calls and by addition within one.
    ASSERT_EQ(joined.size(), once.size());
    for (std::size_t i = 0; i < once.size(); ++i)
    {
        EXPECT_LE(std::abs(joined[i] - once[i]), 1) << "at " << i;
    }
    EXPECT_NEAR(static_cast<double>(once.size()), 4410.0 * 16000.0 / 44100.0, 1.0);
}
