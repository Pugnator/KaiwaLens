/**
 * @file tst_char_spans.cc
 * @brief Where each recognised character sits along its line (spec 067, T019,
 * research R8), from a CTC output built by hand.
 *
 * What is proved here is the mapping from frames to spans. How close the
 * spans come to the true glyph centres on real lines needs the corpus and the
 * engine, and is measured separately.
 */

#include <gtest/gtest.h>

#include "ocr/postprocess.hh"

#include <cstdint>
#include <string>
#include <vector>

using namespace Kaiwa::OCR;

namespace
{

/// A softmaxed output: @p argmax per frame, 0 the blank.
std::vector<float> outputFor(const std::vector<int32_t> &argmax, int32_t numChars)
{
    std::vector<float> out(argmax.size() * static_cast<std::size_t>(numChars), 0.0f);
    for (std::size_t t = 0; t < argmax.size(); ++t)
    {
        out[t * static_cast<std::size_t>(numChars) + static_cast<std::size_t>(argmax[t])] = 1.0f;
    }
    return out;
}

const std::vector<std::string> kDictionary = {"あ", "い", "う"}; // ids 1, 2, 3

} // namespace

TEST(CharSpans, OneSpanPerCharacterAtItsByteOffset)
{
    const auto out = outputFor({0, 1, 1, 0, 2, 0, 0, 3, 3, 3, 0, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 12, 4, kDictionary);
    ASSERT_EQ(r.text, "あいう");
    ASSERT_EQ(r.spans.size(), 3u);
    EXPECT_EQ(r.spans[0].byteOffset, 0u);
    EXPECT_EQ(r.spans[1].byteOffset, 3u); // each is three bytes of UTF-8
    EXPECT_EQ(r.spans[2].byteOffset, 6u);
}

TEST(CharSpans, TheSpansTileTheLineWithoutGaps)
{
    const auto out = outputFor({0, 1, 1, 0, 2, 0, 0, 3, 3, 3, 0, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 12, 4, kDictionary);
    ASSERT_EQ(r.spans.size(), 3u);
    EXPECT_FLOAT_EQ(r.spans[0].start, 0.0f);
    EXPECT_FLOAT_EQ(r.spans[2].end, 1.0f);
    EXPECT_FLOAT_EQ(r.spans[0].end, r.spans[1].start);
    EXPECT_FLOAT_EQ(r.spans[1].end, r.spans[2].start);
    for (const auto &s : r.spans)
    {
        EXPECT_LT(s.start, s.end);
    }
}

TEST(CharSpans, ACharacterHoldingMoreFramesGetsMoreOfTheLine)
{
    // あ holds one frame, い holds six.
    const auto out = outputFor({1, 0, 2, 2, 2, 2, 2, 2, 0, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 10, 4, kDictionary);
    ASSERT_EQ(r.spans.size(), 2u);
    EXPECT_LT(r.spans[0].end - r.spans[0].start, r.spans[1].end - r.spans[1].start);
}

TEST(CharSpans, TheCentreOfACharacterLiesInsideItsOwnSpan)
{
    // う is at frames 7 to 9 of 12: its centre is 8.5 / 12.
    const auto out = outputFor({0, 1, 1, 0, 2, 0, 0, 3, 3, 3, 0, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 12, 4, kDictionary);
    ASSERT_EQ(r.spans.size(), 3u);
    const float centre = 8.5f / 12.0f;
    EXPECT_GE(centre, r.spans[2].start);
    EXPECT_LE(centre, r.spans[2].end);
}

TEST(CharSpans, ARepeatedCharacterSeparatedByABlankIsTwoSpans)
{
    const auto out = outputFor({1, 1, 0, 1, 1, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 6, 4, kDictionary);
    EXPECT_EQ(r.text, "ああ");
    EXPECT_EQ(r.spans.size(), 2u);
}

TEST(CharSpans, NothingRecognisedHasNoSpans)
{
    const auto out = outputFor({0, 0, 0}, 4);
    const RecResult r = recPostprocess(out.data(), 3, 4, kDictionary);
    EXPECT_TRUE(r.text.empty());
    EXPECT_TRUE(r.spans.empty());
}
