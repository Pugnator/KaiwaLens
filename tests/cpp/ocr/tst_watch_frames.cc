#include <gtest/gtest.h>
#include "watch_frames.hh"
#include <algorithm>

using namespace KaiwaUI::Watch;
using Kaiwa::OCR::Raster::Image;
using namespace std::chrono_literals;

namespace
{
void patch(Image &image, int left, int top, int width = 100, int height = 20)
{
    for (int y = top; y < top + height; ++y)
    {
        std::fill_n(image.row(y) + left * image.channels, width * image.channels, uint8_t{255});
    }
}
} // namespace

TEST(WatchFrames, FindsSparseTextOutsideRememberedBoxesAfterBlank)
{
    FrameMemory memory;
    Image blank(1920, 1080, 3), first = blank, moved = blank;
    patch(first, 100, 100);
    patch(moved, 100, 500);
    const auto now = FrameMemory::Clock::time_point{};
    ASSERT_TRUE(memory.needsRecognition(first, 1, {}, false, 2, now));
    ASSERT_TRUE(memory.needsRecognition(blank, 1, {{100, 100, 100, 20}}, false, 2, now + 100ms));
    EXPECT_TRUE(memory.needsRecognition(moved, 1, {}, false, 2, now + 200ms));
    EXPECT_FALSE(memory.needsRecognition(moved, 1, {}, false, 2, now + 300ms));
}

TEST(WatchFrames, BlankFramesWaitForBoundedProbeButNewTextDoesNot)
{
    FrameMemory memory;
    Image blank(1920, 1080, 3), text = blank;
    const auto now = FrameMemory::Clock::time_point{};
    ASSERT_TRUE(memory.needsRecognition(blank, 1, {}, false, 2, now));
    for (auto elapsed = 100ms; elapsed < FrameMemory::discoveryInterval; elapsed += 100ms)
    {
        EXPECT_FALSE(memory.needsRecognition(blank, 1, {}, false, 2, now + elapsed));
    }
    EXPECT_TRUE(memory.needsRecognition(blank, 1, {}, false, 2, now + FrameMemory::discoveryInterval));
    patch(text, 1870, 1050, 40, 20); // partial tiles at the region edge
    EXPECT_TRUE(memory.needsRecognition(text, 1, {}, false, 2, now + FrameMemory::discoveryInterval + 100ms));
}

TEST(WatchFrames, ConfirmationAndRearmBypassTheGate)
{
    FrameMemory memory;
    const Image blank(100, 70, 3);
    const auto now = FrameMemory::Clock::time_point{};
    ASSERT_TRUE(memory.needsRecognition(blank, 1, {}, false, 2, now));
    EXPECT_TRUE(memory.needsRecognition(blank, 1, {}, true, 2, now + 100ms));
    EXPECT_TRUE(memory.needsRecognition(blank, 2, {}, false, 2, now + 200ms));
    EXPECT_TRUE(memory.needsRecognition(Image(101, 70, 3), 2, {}, false, 2, now + 300ms));
}

TEST(WatchFrames, ProbeRetriesChangesBelowLocalThreshold)
{
    FrameMemory memory;
    Image frame(1920, 1080, 3);
    const auto now = FrameMemory::Clock::time_point{};
    ASSERT_TRUE(memory.needsRecognition(frame, 1, {}, false, 2, now));
    patch(frame, 100, 500, 1, 1);
    EXPECT_FALSE(memory.needsRecognition(frame, 1, {}, false, 2, now + 100ms));
    EXPECT_TRUE(memory.needsRecognition(frame, 1, {}, false, 2, now + FrameMemory::discoveryInterval));
}
