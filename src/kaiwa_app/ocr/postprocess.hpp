#pragma once
/// @file postprocess.hpp
/// @brief PaddleOCR post-processing: DB detection output → polygons,
///        CTC recognition output → text strings.

#ifdef KAIWA_HAS_PADDLEOCR

#include <string>
#include <vector>
#include <opencv2/core.hpp>

namespace Kaiwa::OCR
{

    /// A detected text polygon with area information.
    struct DetectedBox
    {
        std::vector<cv::Point2f> polygon; ///< 4-point bounding quad
        float score = 0.f;                ///< Detection confidence
    };

    /// Post-process the DB detection model output.
    /// @param output       Raw model output (probability map), shape [1, 1, H, W].
    /// @param out_h        Output map height.
    /// @param out_w        Output map width.
    /// @param ratio_h      Height ratio (original / resized) for coordinate mapping.
    /// @param ratio_w      Width ratio (original / resized) for coordinate mapping.
    /// @param box_thresh   Minimum box threshold (default 0.6).
    /// @param unclip_ratio Polygon expansion ratio (default 1.5).
    /// @return             Vector of detected text regions as 4-point polygons.
    std::vector<DetectedBox> detPostprocess(
        const float *output, int out_h, int out_w,
        float ratio_h, float ratio_w,
        float box_thresh = 0.6f,
        float unclip_ratio = 1.5f);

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
    };

    RecResult recPostprocess(
        const float *output, int seq_len, int num_chars,
        const std::vector<std::string> &dictionary);

    /// Load the character dictionary from a file (one character per line).
    /// Index 0 is reserved for blank; dictionary entries start at index 1.
    std::vector<std::string> loadDictionary(const std::string &path);

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
