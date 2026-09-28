/// @file preprocess.cc
/// @brief Implementation of PaddleOCR pre-processing routines.

#ifdef KAIWA_HAS_PADDLEOCR

#include "preprocess.hpp"
#include "ocr/raster.hpp"
#include <cstring>
#include <algorithm>
#include <cmath>
#include <opencv2/imgproc.hpp>
#if CV_VERSION_MAJOR >= 5
// OpenCV 5 moved contourArea/boundingRect/minAreaRect/getPerspectiveTransform
// out of imgproc into the new geometry module (#330). Same cv:: namespace and
// same signatures, so only the include changes; imgproc is still needed for
// findContours, dilate, cvtColor and the rest.
#include <opencv2/geometry.hpp>
#endif

namespace Kaiwa::OCR
{

// ImageNet normalisation constants used by PP-OCR detection model.
static constexpr float kDetMean[3] = {0.485f, 0.456f, 0.406f};
static constexpr float kDetStd[3] = {0.229f, 0.224f, 0.225f};

// PP-OCR recognition model uses uniform 0.5 mean/std.
static constexpr float kRecMean[3] = {0.5f, 0.5f, 0.5f};
static constexpr float kRecStd[3] = {0.5f, 0.5f, 0.5f};

/// Take a three-channel image to CHW float32 with the given normalisation.
static std::vector<float> normalizeAndTranspose(const Raster::Image &img, const float mean[3], const float std[3])
{
    const std::size_t c = 3;
    const int h = img.height;
    const int w = img.width;
    const std::size_t plane = static_cast<std::size_t>(h) * static_cast<std::size_t>(w);
    std::vector<float> out(c * plane);

    for (int y = 0; y < h; ++y)
    {
        const uint8_t *row = img.row(y);
        const std::size_t rowStart = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
        for (int x = 0; x < w; ++x)
        {
            // OpenCV stores BGR
            float b = static_cast<float>(row[x * 3 + 0]) / 255.f;
            float g = static_cast<float>(row[x * 3 + 1]) / 255.f;
            float r = static_cast<float>(row[x * 3 + 2]) / 255.f;
            // PP-OCR expects RGB order in CHW
            const std::size_t at = rowStart + static_cast<std::size_t>(x);
            out[0 * plane + at] = (r - mean[0]) / std[0];
            out[1 * plane + at] = (g - mean[1]) / std[1];
            out[2 * plane + at] = (b - mean[2]) / std[2];
        }
    }
    return out;
}

/// Spec 019: read a cv::Mat without copying it. The Mat is still the
/// capture type - replacing THAT is the last step of this work - but no
/// OpenCV algorithm runs on it here any more.
static Raster::ImageView viewOf(const cv::Mat &m)
{
    return Raster::ImageView{m.data, m.cols, m.rows, m.channels(), static_cast<int>(m.step)};
}

DetPreResult detPreprocess(const cv::Mat &src, int max_side)
{
    DetPreResult res;
    if (src.empty())
    {
        return res;
    }

    const Raster::Image img = Raster::toThreeChannel(viewOf(src));
    if (img.empty())
    {
        return res;
    }

    int h = img.height;
    int w = img.width;

    // Scale so the longest side <= max_side
    float ratio = 1.f;
    if ((std::max)(h, w) > max_side)
    {
        ratio = static_cast<float>(max_side) / static_cast<float>((std::max)(h, w));
    }

    int new_h = static_cast<int>(std::round(static_cast<float>(h) * ratio));
    int new_w = static_cast<int>(std::round(static_cast<float>(w) * ratio));

    // Round to multiple of 32
    new_h = (std::max)(32, ((new_h + 31) / 32) * 32);
    new_w = (std::max)(32, ((new_w + 31) / 32) * 32);

    const Raster::Image resized = Raster::resizeBilinear(img.view(), new_w, new_h);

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
    {
        return res;
    }

    const Raster::Image img = Raster::toThreeChannel(viewOf(src));
    if (img.empty())
    {
        return res;
    }

    // Resize to rec_height keeping aspect ratio.
    // PP-OCR rec model accepts dynamic width via DynamicDimension axes,
    // so we allow widths up to max_width without squashing the text.
    float aspect = static_cast<float>(img.width) / static_cast<float>(img.height);
    int new_w = static_cast<int>(std::ceil(static_cast<float>(rec_height) * aspect));
    new_w = (std::max)(1, (std::min)(new_w, max_width));

    const Raster::Image resized = Raster::resizeBilinear(img.view(), new_w, rec_height);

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
    {
        return {};
    }

    // Order: top-left, top-right, bottom-right, bottom-left
    const auto &tl = polygon[0];
    const auto &tr = polygon[1];
    const auto &br = polygon[2];
    const auto &bl = polygon[3];

    // std::pow(float, int) is double; the sides are kept as float.
    float top_w = static_cast<float>(std::sqrt(std::pow(tr.x - tl.x, 2) + std::pow(tr.y - tl.y, 2)));
    float bottom_w = static_cast<float>(std::sqrt(std::pow(br.x - bl.x, 2) + std::pow(br.y - bl.y, 2)));
    float left_h = static_cast<float>(std::sqrt(std::pow(bl.x - tl.x, 2) + std::pow(bl.y - tl.y, 2)));
    float right_h = static_cast<float>(std::sqrt(std::pow(br.x - tr.x, 2) + std::pow(br.y - tr.y, 2)));

    int dst_w = static_cast<int>((std::max)(top_w, bottom_w));
    int dst_h = static_cast<int>((std::max)(left_h, right_h));
    if (dst_w <= 0 || dst_h <= 0)
    {
        return {};
    }

    // Spec 019 step 4. Solved DESTINATION to SOURCE, which is the
    // direction the resampler walks; cv::warpPerspective takes the forward
    // map and inverts it internally, so this is the same map with one
    // fewer step that can lose precision.
    const Geom::PointF dstPts[4] = {{0.f, 0.f},
                                    {static_cast<float>(dst_w - 1), 0.f},
                                    {static_cast<float>(dst_w - 1), static_cast<float>(dst_h - 1)},
                                    {0.f, static_cast<float>(dst_h - 1)}};
    const Geom::PointF srcPts[4] = {{tl.x, tl.y}, {tr.x, tr.y}, {br.x, br.y}, {bl.x, bl.y}};

    Raster::Perspective toSrc;
    if (!Raster::solvePerspective(dstPts, srcPts, toSrc))
    {
        // Three of the four corners are collinear. A detector can produce
        // that on a one-pixel-tall box, and it is not a crash, it is a box
        // with nothing in it.
        return {};
    }

    const Raster::Image cropped = Raster::warpPerspective(viewOf(src), toSrc, dst_w, dst_h);
    if (cropped.empty())
    {
        return {};
    }

    // Back into a Mat, because the Mat is still the type this function
    // returns. That is the last thing to go and it goes all at once.
    cv::Mat out(dst_h, dst_w, CV_MAKETYPE(CV_8U, cropped.channels));
    for (int y = 0; y < dst_h; ++y)
    {
        std::memcpy(out.ptr<uint8_t>(y), cropped.row(y),
                    static_cast<std::size_t>(dst_w) * static_cast<std::size_t>(cropped.channels));
    }
    return out;
}

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
