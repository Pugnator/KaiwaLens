#include <cstdint>
/// @file tst_det_rescale.cc
/// @brief The multi-scale detection merge that rescues oversized glyphs (#386).
///
/// DB's probability map goes hollow when the glyphs are far larger than
/// anything it was trained on: it fires along the stroke edges instead of
/// filling the character, and a headline comes back as dozens of specks
/// rather than one line. The engine answers by re-detecting at half scale;
/// `mergeRescaledBoxes` decides what of that coarser pass is allowed to
/// replace what of the first.
///
/// These are the decisions, not the inference — no models, no images. What
/// matters is that a coarse box earns its place by accounting for debris,
/// and that a coarse pass which merely blurs real lines together cannot
/// swallow them.

#ifdef KAIWA_HAS_PADDLEOCR

#include <gtest/gtest.h>

#include "ocr/postprocess.hh"

using Kaiwa::OCR::countFragments;
using Kaiwa::OCR::DetectedBox;
using Kaiwa::OCR::kFragmentLongSide;
using Kaiwa::OCR::mergeRescaledBoxes;

namespace
{

/// An axis-aligned box, sized in source-image pixels and told separately how
/// large the detector saw it. The two differ by the detection scale, which is
/// the whole point: a half-scale pass reports half the detector-space size
/// for the same region of the source image.
DetectedBox boxAt(float x, float y, float w, float h, float detectorLongSide)
{
    DetectedBox box;
    box.score = 0.9f;
    box.detector_long_side = detectorLongSide;
    box.polygon = {{x, y}, {x + w, y}, {x + w, y + h}, {x, y + h}};
    return box;
}

/// A stroke speck: small in the source image and, crucially, below the
/// fragment threshold in detector space.
DetectedBox fragmentAt(float x, float y)
{
    return boxAt(x, y, 10.f, 10.f, kFragmentLongSide - 1.f);
}

} // namespace

// ──────────────────────────────────────────────────────────────────────
// countFragments classifies by what the detector saw, not by source size.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, FragmentsAreCountedInDetectorSpace)
{
    std::vector<DetectedBox> boxes = {
        fragmentAt(10.f, 10.f),
        fragmentAt(30.f, 10.f),
        // Same 10x10 patch of the source image, but a coarser pass would have
        // seen it larger still — size in the source image says nothing.
        boxAt(50.f, 10.f, 10.f, 10.f, kFragmentLongSide + 1.f),
        boxAt(0.f, 100.f, 400.f, 40.f, 300.f),
    };

    EXPECT_EQ(countFragments(boxes), 2u);
}

// ──────────────────────────────────────────────────────────────────────
// The rescue: one coarse box replaces the debris it covers, and the
// part-of-a-glyph boxes that lie under it.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, CoarseBoxReplacesTheDebrisItCovers)
{
    std::vector<DetectedBox> fine;
    for (int32_t i = 0; i < 12; ++i)
    {
        fine.push_back(fragmentAt(110.f + static_cast<float>(i) * 20.f, 120.f));
    }
    // Half of a shattered glyph: big enough not to be a fragment, still only
    // a piece of the line.
    fine.push_back(boxAt(300.f, 100.f, 200.f, 120.f, 150.f));
    // Ordinary text elsewhere on the page, which the coarse pass says nothing
    // about and which must survive untouched.
    fine.push_back(boxAt(100.f, 600.f, 400.f, 30.f, 300.f));

    const std::vector<DetectedBox> coarse = {
        boxAt(100.f, 90.f, 500.f, 150.f, 190.f),
    };

    const auto merged = mergeRescaledBoxes(fine, coarse);

    ASSERT_EQ(merged.size(), 2u);
    EXPECT_EQ(countFragments(merged), 0u) << "every speck under the rescued box should be gone";
    // Reading order: the rescued headline first, the body text after it.
    EXPECT_FLOAT_EQ(merged[0].polygon[0].y, 90.f);
    EXPECT_FLOAT_EQ(merged[1].polygon[0].y, 600.f);
}

// ──────────────────────────────────────────────────────────────────────
// A coarse box that covers no debris is not evidence of anything — it is
// the ordinary case of a downscaled pass blurring two lines into one blob,
// and it must not displace the lines it blurred.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, CoarseBlobOverRealLinesIsRejected)
{
    const std::vector<DetectedBox> fine = {
        boxAt(100.f, 100.f, 400.f, 30.f, 300.f),
        boxAt(100.f, 140.f, 400.f, 30.f, 300.f),
    };
    const std::vector<DetectedBox> coarse = {
        boxAt(100.f, 95.f, 400.f, 80.f, 150.f),
    };

    const auto merged = mergeRescaledBoxes(fine, coarse);

    ASSERT_EQ(merged.size(), 2u);
    EXPECT_FLOAT_EQ(merged[0].polygon[0].y, 100.f);
    EXPECT_FLOAT_EQ(merged[1].polygon[0].y, 140.f);
}

// ──────────────────────────────────────────────────────────────────────
// Debris the coarse pass did not account for stays. It may be a lone small
// character rather than a stroke, and dropping it would lose real text to
// a heuristic that was never about it.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, UnclaimedFragmentsSurvive)
{
    std::vector<DetectedBox> fine;
    for (int32_t i = 0; i < 6; ++i)
    {
        fine.push_back(fragmentAt(110.f + static_cast<float>(i) * 20.f, 120.f));
    }
    const auto lonely = fragmentAt(900.f, 700.f);
    fine.push_back(lonely);

    const std::vector<DetectedBox> coarse = {
        boxAt(100.f, 110.f, 250.f, 40.f, 190.f),
    };

    const auto merged = mergeRescaledBoxes(fine, coarse);

    ASSERT_EQ(merged.size(), 2u);
    EXPECT_EQ(countFragments(merged), 1u);
    const auto &kept = merged[1];
    EXPECT_FLOAT_EQ(kept.polygon[0].x, lonely.polygon[0].x);
    EXPECT_FLOAT_EQ(kept.polygon[0].y, lonely.polygon[0].y);
}

// ──────────────────────────────────────────────────────────────────────
// A coarse pass that is itself shattered rescues nothing: its own specks
// are not lines, whatever they sit on top of.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, CoarseFragmentsCannotRescue)
{
    std::vector<DetectedBox> fine;
    for (int32_t i = 0; i < 10; ++i)
    {
        fine.push_back(fragmentAt(110.f + static_cast<float>(i) * 20.f, 120.f));
    }
    std::vector<DetectedBox> coarse;
    for (int32_t i = 0; i < 4; ++i)
    {
        coarse.push_back(fragmentAt(120.f + static_cast<float>(i) * 40.f, 125.f));
    }

    EXPECT_EQ(mergeRescaledBoxes(fine, coarse).size(), fine.size());
}

// ──────────────────────────────────────────────────────────────────────
// Nothing to rescue: the first pass is returned as it was.
// ──────────────────────────────────────────────────────────────────────
TEST(DetRescale, CleanDetectionIsLeftAlone)
{
    const std::vector<DetectedBox> fine = {
        boxAt(100.f, 100.f, 400.f, 30.f, 300.f),
        boxAt(100.f, 140.f, 400.f, 30.f, 300.f),
    };

    EXPECT_EQ(mergeRescaledBoxes(fine, {}).size(), 2u);
    EXPECT_EQ(countFragments(fine), 0u);
}

#endif // KAIWA_HAS_PADDLEOCR
