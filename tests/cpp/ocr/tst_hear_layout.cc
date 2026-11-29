/**
 * @file tst_hear_layout.cc
 * @brief Hear's sizing rules (spec 066 T012): what the selection preview
 * promises, and which sentences the transcript keeps.
 */

#include <gtest/gtest.h>

#include "hear_layout.hh"

#include <cstddef>
#include <vector>

using namespace KaiwaUI::HearLayout;

namespace
{
// The strip's numbers at 32 px (Strip::metrics): rows of 32 * 1.5 + 1, padding
// 12 at the sides and 8 above and below, 10 after each word.
constexpr float kRow = 49.0f;
constexpr float kPadX = 12.0f;
constexpr float kPadY = 8.0f;
constexpr float kGap = 10.0f;
const std::vector<float> kSample = {96.0f, 32.0f, 64.0f, 160.0f}; // 日本語 を 勉強 しています
} // namespace

TEST(HearPreview, RowsFitInsideThePaddingAsTheStripLaysThemOut)
{
    // 100 px holds one row once the padding is taken: the preview without the
    // padding promised two, which the strip could not show.
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 800.0f, 100.0f).rows, 1);
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 800.0f, 2.0f * kRow + 2.0f * kPadY).rows, 2);
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 800.0f, 2.0f * kRow + 2.0f * kPadY - 1.0f).rows, 1);
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 800.0f, kRow).rows, 0);
}

TEST(HearPreview, AWordJoinsTheRowOnlyWithItsGapInsideThePadding)
{
    // Every word with its gap: 106 + 42 + 74 + 170 = 392, inside 392 + 24.
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 416.0f, 200.0f).columns, 4);
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 415.0f, 200.0f).columns, 3);
    // The first word always takes its row, as the strip places it.
    EXPECT_EQ(previewFit(kSample, kGap, kRow, kPadX, kPadY, 40.0f, 200.0f).columns, 1);
}

TEST(HearTranscript, KeepsTheNewestSentencesThatFitDroppingTheFewest)
{
    // Ten sentences, room for three: the seven oldest go.
    const auto threeFit = [](std::size_t from) { return 10 - from <= 3; };
    EXPECT_EQ(oldestKept(10, threeFit), 7u);
    // All fit: none goes.
    EXPECT_EQ(oldestKept(10, [](std::size_t) { return true; }), 0u);
    // None fits, not even the newest alone: all go, and it turns pages itself.
    EXPECT_EQ(oldestKept(10, [](std::size_t) { return false; }), 10u);
    EXPECT_EQ(oldestKept(0, [](std::size_t) { return true; }), 0u);
}

TEST(HearTranscript, AsksAboutFewLayoutsNotEverySentence)
{
    // Each question lays the line out once: halving asks about ten of 1000.
    std::size_t asked = 0;
    const auto fits = [&](std::size_t from)
    {
        ++asked;
        return 1000 - from <= 40;
    };
    EXPECT_EQ(oldestKept(1000, fits), 960u);
    EXPECT_LE(asked, 10u);
}
