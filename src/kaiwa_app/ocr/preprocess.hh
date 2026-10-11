#pragma once
#include <cstdint>
/// @file preprocess.hh
/// @brief PaddleOCR pre-processing: image normalization and tensor preparation for
///        DB-based text detection and CRNN-based text recognition.

#ifdef KAIWA_HAS_PADDLEOCR

#include <vector>

#include "raster.hh"

namespace Kaiwa::OCR
{

/// Pre-process an image for the PP-OCR detection model (DB).
/// 1. Resize longest side to max_side_len, keeping aspect ratio.
/// 2. Round dimensions to nearest multiple of 32.
/// 3. Normalise with ImageNet mean/std.
/// 4. Convert HWC → CHW float32.
///
/// @param src        Input BGR image, three channels.
/// @param max_side   Maximum side length (default 960).
/// @return           CHW float32 tensor data.  outH and outW written to params.
struct DetPreResult
{
    std::vector<float> tensor; ///< CHW float32 data
    int32_t height = 0;        ///< Padded/resized height
    int32_t width = 0;         ///< Padded/resized width
    float ratio_h = 1.f;       ///< Scale factor (original / resized)
    float ratio_w = 1.f;
};

DetPreResult detPreprocess(const Raster::ImageView &src, int32_t max_side = 960);

/// Pre-process a cropped text-line image for the PP-OCR recognition model (CRNN).
/// 1. Resize to fixed height (48) keeping aspect ratio, clamp width to max_width.
/// 2. Normalise with ImageNet mean/std.
/// 3. Convert HWC → CHW float32.
/// 4. Pad width to max_width with zeros.
///
/// @param src        Cropped BGR text-line image, three channels.
/// @param rec_height Fixed recognition height (default 48).
/// @param max_width  Maximum recognition width (default 320).
struct RecPreResult
{
    std::vector<float> tensor;
    int32_t height = 0;
    int32_t width = 0; ///< Actual (pre-pad) width; tensor is padded to max_width
    int32_t padded_width = 0;
};

RecPreResult recPreprocess(const Raster::ImageView &src, int32_t rec_height = 48, int32_t max_width = 1280);

/// Reflow separated glyphs in an upright column into a horizontal line.
/// Uses foreground geometry only; touching/oversized glyph runs fall back
/// to the model's quarter-turn column convention. Keeps small glyphs small.
/// Closely spaced spans sharing an x extent with two wide glyphs are turned
/// together as a sideways run. Pass false for the upright-only baseline.
Raster::Image reflowVerticalText(const Raster::ImageView &column, bool turnSidewaysRuns = true);

/// Crop a text region from a full image given its 4-point polygon
/// and apply perspective transform to get an axis-aligned rectangle.
Raster::Image cropTextRegion(const Raster::ImageView &src, const std::vector<Geom::PointF> &polygon,
                             float end_margin = 0.f);

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
