#pragma once
#include <cstdint>
/// @file postprocess.hh
/// @brief PaddleOCR post-processing: DB detection output → polygons,
///        CTC recognition output → text strings.

#ifdef KAIWA_HAS_PADDLEOCR

#include <string>
#include <vector>

#include "char_span.hh"
#include "geometry.hh"
#include "raster.hh"

namespace Kaiwa::OCR
{

/// A detected text polygon with area information.
struct DetectedBox
{
    std::vector<Geom::PointF> polygon; ///< 4-point bounding quad, in source-image coordinates
    float score = 0.f;                 ///< Detection confidence
    /// The box's longest edge in the detector's own input pixels rather than
    /// the source image's. The detector's receptive field is a fixed number
    /// of those pixels, so this — and not the source-image size — is what
    /// says whether a box is a plausible line of text or a piece of one.
    float detector_long_side = 0.f;
};

/// A box whose long side is under this many detector-input pixels is too
/// small to be a line of text; it is a fragment of a single glyph's stroke.
///
/// That is what DB produces when the glyphs are far larger than anything it
/// was trained on: the probability map goes hollow, firing along the stroke
/// edges instead of filling the character, and one headline shatters into
/// dozens of specks. Real small print does not do this — it yields short
/// boxes that are still line-shaped.
inline constexpr float kFragmentLongSide = 16.f;

/// Fragments a coarse box must account for before it may displace the
/// fine-scale boxes underneath it. Several, so that a coarse pass which
/// merely blurs two real lines into one blob cannot swallow them.
inline constexpr std::size_t kFragmentsPerRescue = 3;

/// How many of `boxes` are fragments rather than lines of text.
std::size_t countFragments(const std::vector<DetectedBox> &boxes);

/// Post-process the DB detection model output.
/// @param output       Raw model output (probability map), shape [1, 1, H, W].
/// @param out_h        Output map height.
/// @param out_w        Output map width.
/// @param ratio_h      Height ratio (original / resized) for coordinate mapping.
/// @param ratio_w      Width ratio (original / resized) for coordinate mapping.
/// @param box_thresh   Minimum box threshold (default 0.6).
/// @param unclip_ratio Polygon expansion ratio (default 1.5).
/// @return             Vector of detected text regions as 4-point polygons.
std::vector<DetectedBox> detPostprocess(const float *output, int32_t out_h, int32_t out_w, float ratio_h, float ratio_w,
                                        float box_thresh = 0.6f, float unclip_ratio = 1.5f);

/// Substitute a coarser detection pass into a shattered fine one.
///
/// Called when `fine` came back as stroke debris rather than text (see
/// `kFragmentLongSide`). A box from `coarse` is rescued only where it covers
/// `kFragmentsPerRescue` of that debris, and a rescued box then supersedes
/// every fine box beneath it — both the fragments it accounts for and the
/// larger part-of-a-glyph boxes that overlap it.
///
/// Fine boxes that no rescue touches are kept as they were, so a page with
/// one huge headline over ordinary body text keeps the body text, read at
/// the resolution it needs.
///
/// @param fine   Boxes from the full-scale pass, fragments included.
/// @param coarse Boxes from the downscaled pass.
/// @return       `fine` with the rescued boxes substituted in, in reading
///               order; `fine` unchanged if nothing qualified.
std::vector<DetectedBox> mergeRescaledBoxes(const std::vector<DetectedBox> &fine,
                                            const std::vector<DetectedBox> &coarse);

/// Post-process the CTC recognition model output (greedy decode).
/// @param output     Raw model output (logits), shape [1, seq_len, num_chars].
/// @param seq_len    Sequence length.
/// @param num_chars  Number of character classes (including blank at index 0).
/// @param dictionary Character dictionary loaded from japan_dict.txt.
/// @return           Decoded text string and average confidence.
struct RecResult
{
    std::string text;
    float confidence = 0.f;
    /// One per character of @c text (spec 067 R8): where along the line the
    /// frames of that character lie, the spans tiling 0..1.
    std::vector<CharSpan> spans;
};

RecResult recPostprocess(const float *output, int32_t seq_len, int32_t num_chars,
                         const std::vector<std::string> &dictionary);

/// How tall the glyphs of a recognised line are (spec 036): the extent of
/// the ink across @p lineCrop, a crop of the line laid horizontally (a
/// column already turned), in its pixels; 0 when there is no ink to measure.
/// The ink is the smaller of the two classes Otsu's threshold finds, so dark
/// text on light and light text on dark measure alike. A row counts as ink
/// only when enough of it is (stray specks do not), and of the bands of ink
/// rows, the heaviest is the line: a sliver of the line above or of the
/// page's furigana at the crop's edge is not counted.
float measureGlyphSize(const Raster::ImageView &lineCrop);

/// Load the character dictionary from a file (one character per line).
/// Index 0 is reserved for blank; dictionary entries start at index 1.
std::vector<std::string> loadDictionary(const std::string &path);

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
