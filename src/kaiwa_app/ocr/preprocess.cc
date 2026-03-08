/// @file preprocess.cc
/// @brief Implementation of PaddleOCR pre-processing routines.

#ifdef KAIWA_HAS_PADDLEOCR

#include "preprocess.hpp"
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>

namespace Kaiwa::OCR
{

    // ImageNet normalisation constants used by PP-OCR detection model.
    static constexpr float kDetMean[3] = {0.485f, 0.456f, 0.406f};
    static constexpr float kDetStd[3] = {0.229f, 0.224f, 0.225f};

    // PP-OCR recognition model uses uniform 0.5 mean/std.
    static constexpr float kRecMean[3] = {0.5f, 0.5f, 0.5f};
    static constexpr float kRecStd[3] = {0.5f, 0.5f, 0.5f};

    /// Convert a BGR CV_8UC3 Mat to CHW float32 with given mean/std normalisation.
    static std::vector<float> normalizeAndTranspose(const cv::Mat &img,
                                                    const float mean[3],
                                                    const float std[3])
    {
        const int c = 3;
        const int h = img.rows;
        const int w = img.cols;
        std::vector<float> out(c * h * w);

        for (int y = 0; y < h; ++y)
        {
            const uint8_t *row = img.ptr<uint8_t>(y);
            for (int x = 0; x < w; ++x)
            {
                // OpenCV stores BGR
                float b = row[x * 3 + 0] / 255.f;
                float g = row[x * 3 + 1] / 255.f;
                float r = row[x * 3 + 2] / 255.f;
                // PP-OCR expects RGB order in CHW
                out[0 * h * w + y * w + x] = (r - mean[0]) / std[0];
                out[1 * h * w + y * w + x] = (g - mean[1]) / std[1];
                out[2 * h * w + y * w + x] = (b - mean[2]) / std[2];
            }
        }
        return out;
    }

    DetPreResult detPreprocess(const cv::Mat &src, int max_side)
    {
        DetPreResult res;
        if (src.empty())
            return res;

        cv::Mat img;
        if (src.channels() == 4)
            cv::cvtColor(src, img, cv::COLOR_BGRA2BGR);
        else if (src.channels() == 1)
            cv::cvtColor(src, img, cv::COLOR_GRAY2BGR);
        else
            img = src;

        int h = img.rows;
        int w = img.cols;

        // Scale so the longest side <= max_side
        float ratio = 1.f;
        if ((std::max)(h, w) > max_side)
        {
            ratio = static_cast<float>(max_side) / static_cast<float>((std::max)(h, w));
        }

        int new_h = static_cast<int>(std::round(h * ratio));
        int new_w = static_cast<int>(std::round(w * ratio));

        // Round to multiple of 32
        new_h = (std::max)(32, ((new_h + 31) / 32) * 32);
        new_w = (std::max)(32, ((new_w + 31) / 32) * 32);

        cv::Mat resized;
        cv::resize(img, resized, cv::Size(new_w, new_h), 0, 0, cv::INTER_LINEAR);

        res.tensor = normalizeAndTranspose(resized, kDetMean, kDetStd);
        res.height = new_h;
        res.width = new_w;
        res.ratio_h = static_cast<float>(h) / static_cast<float>(new_h);
        res.ratio_w = static_cast<float>(w) / static_cast<float>(new_w);
        return res;
    }

    RecPreResult recPreprocess(const cv::Mat &src, int rec_height, int max_width)
    {
        RecPreResult res;
        if (src.empty())
            return res;

        cv::Mat img;
        if (src.channels() == 4)
            cv::cvtColor(src, img, cv::COLOR_BGRA2BGR);
        else if (src.channels() == 1)
            cv::cvtColor(src, img, cv::COLOR_GRAY2BGR);
        else
            img = src;

        // Resize to rec_height keeping aspect ratio.
        // PP-OCR rec model accepts dynamic width via DynamicDimension axes,
        // so we allow widths up to max_width without squashing the text.
        float aspect = static_cast<float>(img.cols) / static_cast<float>(img.rows);
        int new_w = static_cast<int>(std::ceil(rec_height * aspect));
        new_w = (std::max)(1, (std::min)(new_w, max_width));

        cv::Mat resized;
        cv::resize(img, resized, cv::Size(new_w, rec_height), 0, 0, cv::INTER_LINEAR);

        // Use actual width (no padding) — the ONNX rec model supports dynamic width
        // via its DynamicDimension axes, and padding with black pixels degrades accuracy.
        // Recognition model uses mean/std=[0.5,0.5,0.5] (not ImageNet).
        res.tensor = normalizeAndTranspose(resized, kRecMean, kRecStd);
        res.height = rec_height;
        res.width = new_w;
        res.padded_width = new_w; // Dynamic: equals actual content width
        return res;
    }

    cv::Mat cropTextRegion(const cv::Mat &src, const std::vector<cv::Point2f> &polygon)
    {
        if (polygon.size() != 4 || src.empty())
            return {};

        // Order: top-left, top-right, bottom-right, bottom-left
        const auto &tl = polygon[0];
        const auto &tr = polygon[1];
        const auto &br = polygon[2];
        const auto &bl = polygon[3];

        float top_w = std::sqrt(std::pow(tr.x - tl.x, 2) + std::pow(tr.y - tl.y, 2));
        float bottom_w = std::sqrt(std::pow(br.x - bl.x, 2) + std::pow(br.y - bl.y, 2));
        float left_h = std::sqrt(std::pow(bl.x - tl.x, 2) + std::pow(bl.y - tl.y, 2));
        float right_h = std::sqrt(std::pow(br.x - tr.x, 2) + std::pow(br.y - tr.y, 2));

        int dst_w = static_cast<int>((std::max)(top_w, bottom_w));
        int dst_h = static_cast<int>((std::max)(left_h, right_h));
        if (dst_w <= 0 || dst_h <= 0)
            return {};

        std::vector<cv::Point2f> dst_pts = {
            {0.f, 0.f},
            {static_cast<float>(dst_w - 1), 0.f},
            {static_cast<float>(dst_w - 1), static_cast<float>(dst_h - 1)},
            {0.f, static_cast<float>(dst_h - 1)}};

        cv::Mat M = cv::getPerspectiveTransform(polygon, dst_pts);
        cv::Mat cropped;
        cv::warpPerspective(src, cropped, M, cv::Size(dst_w, dst_h),
                            cv::INTER_LINEAR, cv::BORDER_REPLICATE);
        return cropped;
    }

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
