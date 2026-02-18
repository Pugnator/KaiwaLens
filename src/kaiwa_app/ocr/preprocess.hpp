#pragma once
/// @file preprocess.hpp
/// @brief PaddleOCR pre-processing: image normalization and tensor preparation for
///        DB-based text detection and CRNN-based text recognition.

#ifdef KAIWA_HAS_PADDLEOCR

#include <vector>
#include <opencv2/core.hpp>

namespace Kaiwa::OCR
{

    /// Pre-process an image for the PP-OCR detection model (DB).
    /// 1. Resize longest side to max_side_len, keeping aspect ratio.
    /// 2. Round dimensions to nearest multiple of 32.
    /// 3. Normalise with ImageNet mean/std.
    /// 4. Convert HWC → CHW float32.
    ///
    /// @param src        Input BGR image (CV_8UC3).
    /// @param max_side   Maximum side length (default 960).
    /// @return           CHW float32 tensor data.  outH and outW written to params.
    struct DetPreResult
    {
        std::vector<float> tensor; ///< CHW float32 data
        int height = 0;            ///< Padded/resized height
        int width = 0;             ///< Padded/resized width
        float ratio_h = 1.f;       ///< Scale factor (original / resized)
        float ratio_w = 1.f;
    };

    DetPreResult detPreprocess(const cv::Mat &src, int max_side = 960);

    /// Pre-process a cropped text-line image for the PP-OCR recognition model (CRNN).
    /// 1. Resize to fixed height (48) keeping aspect ratio, clamp width to max_width.
    /// 2. Normalise with ImageNet mean/std.
    /// 3. Convert HWC → CHW float32.
    /// 4. Pad width to max_width with zeros.
    ///
    /// @param src        Cropped BGR text-line image (CV_8UC3).
    /// @param rec_height Fixed recognition height (default 48).
    /// @param max_width  Maximum recognition width (default 320).
    struct RecPreResult
    {
        std::vector<float> tensor;
        int height = 0;
        int width = 0; ///< Actual (pre-pad) width; tensor is padded to max_width
        int padded_width = 0;
    };

    RecPreResult recPreprocess(const cv::Mat &src, int rec_height = 48, int max_width = 1280);

    /// Crop a text region from a full image given its 4-point polygon
    /// and apply perspective transform to get an axis-aligned rectangle.
    cv::Mat cropTextRegion(const cv::Mat &src, const std::vector<cv::Point2f> &polygon);

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
