#include <cstdint>
/// @file postprocess.cc
/// @brief Implementation of PaddleOCR post-processing (DB detection + CTC recognition).

#ifdef KAIWA_HAS_PADDLEOCR

#include "postprocess.hh"
#include "path_utils.hh"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <opencv2/imgproc.hpp>
#if CV_VERSION_MAJOR >= 5
// OpenCV 5 moved contourArea/boundingRect/minAreaRect/getPerspectiveTransform
// out of imgproc into the new geometry module (#330). Same cv:: namespace and
// same signatures, so only the include changes; imgproc is still needed for
// findContours, dilate, cvtColor and the rest.
#include <opencv2/geometry.hpp>
#endif
#include "ocr/geometry.hh"
#include "ocr/raster.hh"
#include "ocr/ocr_log.hh"

namespace Kaiwa::OCR
{

/* ── Spec 019: the geometry is ours now ─────────────────────────────────
 *
 * findContours, contourArea, boundingRect and minAreaRect come from
 * ocr/geometry.cc rather than from OpenCV. They are the four operations
 * this file is built on and the reason OpenCV is in the tree at all.
 *
 * They were validated in isolation first — twelve tests in
 * tst_geometry.cc, four of them differential against OpenCV — but
 * synthetic images are not detector bitmaps, and the spec is explicit
 * that a slightly wrong box is a slightly wrong read. THIS is the change
 * that puts them in front of the real fixtures, and `ocr_smoke_tests` is
 * what says whether they belong there.
 *
 * Everything else here is still OpenCV: fillPoly, dilate, mean, the Mat
 * itself. Those are spec 019 step 3 and each is a few dozen lines.
 */
namespace
{

/// Contours as cv::Point, so the rest of this file is unchanged. The
/// conversion is a copy of a few hundred points per frame and does not
/// show up beside the inference it follows.
std::vector<std::vector<cv::Point>> findContoursIn(const Raster::Mask &mask, Geom::Retrieval mode)
{
    std::vector<std::vector<cv::Point>> out;
    for (const auto &contour : Geom::findContours(mask.view(), mode))
    {
        std::vector<cv::Point> converted;
        converted.reserve(contour.size());
        for (const Geom::Point &pt : contour)
        {
            converted.emplace_back(pt.x, pt.y);
        }
        out.push_back(std::move(converted));
    }
    return out;
}

std::vector<Geom::Point> toGeom(const std::vector<cv::Point> &poly)
{
    std::vector<Geom::Point> pts;
    pts.reserve(poly.size());
    for (const cv::Point &p : poly)
    {
        pts.push_back(Geom::Point{p.x, p.y});
    }
    return pts;
}

double areaOf(const std::vector<cv::Point> &poly)
{
    return Geom::contourArea(toGeom(poly));
}

cv::Rect boundsOf(const std::vector<cv::Point> &poly)
{
    const Geom::Rect r = Geom::boundingRect(toGeom(poly));
    return cv::Rect(r.x, r.y, r.width, r.height);
}

} // namespace

// ---------------------------------------------------------------------------
// Polygon expansion using Vatti clipping (simplified Clipper-like approach
// via OpenCV's approxPolyDP + offset).
// ---------------------------------------------------------------------------

/// Compute the perimeter of a polygon.
static double polygonPerimeter(const std::vector<cv::Point> &poly)
{
    double peri = 0.0;
    for (size_t i = 0; i < poly.size(); ++i)
    {
        auto &a = poly[i];
        auto &b = poly[(i + 1) % poly.size()];
        peri += std::sqrt(std::pow(a.x - b.x, 2) + std::pow(a.y - b.y, 2));
    }
    return peri;
}

/// Expand a polygon outward by a ratio (simplified Clipper unclip).
/// Uses the Minkowski sum approach: offset = area * ratio / perimeter.
static std::vector<cv::Point> unclipPolygon(const std::vector<cv::Point> &poly, float ratio)
{
    double area = std::abs(areaOf(poly));
    double peri = polygonPerimeter(poly);
    if (peri < 1e-6)
    {
        return poly;
    }

    double offset = area * static_cast<double>(ratio) / peri;

    // Use OpenCV's offset approach: dilate the filled polygon
    cv::Rect bbox = boundsOf(poly);
    int32_t pad = static_cast<int32_t>(std::ceil(offset)) + 2;
    int32_t w = bbox.width + 2 * pad;
    int32_t h = bbox.height + 2 * pad;

    Raster::Mask mask(w, h);
    std::vector<Geom::Point> shifted;
    shifted.reserve(poly.size());
    for (auto &p : poly)
    {
        shifted.push_back(Geom::Point{p.x - bbox.x + pad, p.y - bbox.y + pad});
    }
    Raster::fillPolygon(mask, shifted, 255);

    // Dilate
    int32_t ksize = static_cast<int32_t>(std::ceil(offset * 2));
    if (ksize < 1)
    {
        ksize = 1;
    }
    if (ksize % 2 == 0)
    {
        ksize += 1;
    }
    Raster::dilate(mask, Raster::ellipseKernel(ksize), ksize);

    // Find the expanded contour
    std::vector<std::vector<cv::Point>> expanded_contours = findContoursIn(mask, Geom::Retrieval::External);
    if (expanded_contours.empty())
    {
        return poly;
    }

    // Take the largest contour
    auto &biggest = *std::max_element(expanded_contours.begin(), expanded_contours.end(),
                                      [](const auto &a, const auto &b) { return areaOf(a) < areaOf(b); });

    // Shift back
    std::vector<cv::Point> result;
    result.reserve(biggest.size());
    for (auto &p : biggest)
    {
        result.emplace_back(p.x + bbox.x - pad, p.y + bbox.y - pad);
    }
    return result;
}

/// Get a 4-point bounding polygon (minimum area rect) from an arbitrary contour.
static std::vector<cv::Point2f> getMinAreaQuad(const std::vector<cv::Point> &contour)
{
    const Geom::Quad quad = Geom::minAreaRect(toGeom(contour));

    // Order points: top-left, top-right, bottom-right, bottom-left
    std::vector<cv::Point2f> ordered;
    ordered.reserve(4);
    for (const Geom::PointF &c : quad.corner)
    {
        ordered.emplace_back(c.x, c.y);
    }
    // Sort by y first
    std::sort(ordered.begin(), ordered.end(), [](const cv::Point2f &a, const cv::Point2f &b) { return a.y < b.y; });
    // Top two points: left has smaller x
    if (ordered[0].x > ordered[1].x)
    {
        std::swap(ordered[0], ordered[1]);
    }
    // Bottom two points: left has smaller x
    if (ordered[2].x > ordered[3].x)
    {
        std::swap(ordered[2], ordered[3]);
    }

    return {ordered[0], ordered[1], ordered[3], ordered[2]};
}

// ---------------------------------------------------------------------------
// Detection post-processing
// ---------------------------------------------------------------------------

std::vector<DetectedBox> detPostprocess(const float *output, int32_t out_h, int32_t out_w, float ratio_h, float ratio_w,
                                        float box_thresh, float unclip_ratio)
{
    if (!output)
    {
        return {};
    }

    // Threshold the probability map to get binary mask
    constexpr float kBinThresh = 0.3f;
    // The score map was a second copy of `output` and is gone: `output`
    // is already a contiguous float array in exactly this layout, so the
    // averaging below reads it directly.
    Raster::Mask bitmap(out_w, out_h);
    for (int32_t y = 0; y < out_h; ++y)
    {
        for (int32_t x = 0; x < out_w; ++x)
        {
            bitmap.at(x, y) = (output[y * out_w + x] > kBinThresh) ? 255 : 0;
        }
    }

    // Find contours. RETR_LIST: a hole is a candidate too, because a
    // ring-shaped glyph's inside is text as often as it is background.
    std::vector<std::vector<cv::Point>> contours = findContoursIn(bitmap, Geom::Retrieval::List);

    // Process each contour
    constexpr std::size_t kMaxCandidates = 1000;
    constexpr float kMinArea = 3.f;

    std::vector<DetectedBox> results;
    const std::size_t num = (std::min)(contours.size(), kMaxCandidates);

    for (std::size_t i = 0; i < num; ++i)
    {
        auto &contour = contours[i];
        if (contour.size() < 4)
        {
            continue;
        }

        float area = static_cast<float>(std::abs(areaOf(contour)));
        if (area < kMinArea)
        {
            continue;
        }

        // Compute average score inside the contour
        cv::Rect bbox = boundsOf(contour);
        bbox &= cv::Rect(0, 0, out_w, out_h); // Clamp to image
        if (bbox.width <= 0 || bbox.height <= 0)
        {
            continue;
        }

        Raster::Mask mask(bbox.width, bbox.height);
        std::vector<Geom::Point> shifted;
        shifted.reserve(contour.size());
        for (auto &p : contour)
        {
            shifted.push_back(Geom::Point{p.x - bbox.x, p.y - bbox.y});
        }
        Raster::fillPolygon(mask, shifted, 255);

        const float score =
            Raster::maskedMean(output + static_cast<std::size_t>(bbox.y) * static_cast<std::size_t>(out_w) +
                                   static_cast<std::size_t>(bbox.x),
                               bbox.width, bbox.height, out_w, mask);
        if (score < box_thresh)
        {
            continue;
        }

        // Expand the polygon
        auto expanded = unclipPolygon(contour, unclip_ratio);
        if (expanded.size() < 4)
        {
            continue;
        }

        // Get 4-point quad
        auto quad = getMinAreaQuad(expanded);

        // Record the size the detector saw before mapping out of its
        // coordinate space, where that size can no longer be recovered:
        // ratio_w and ratio_h differ, so a rotated box's edge length does
        // not scale back by either one.
        const float top = std::hypot(quad[1].x - quad[0].x, quad[1].y - quad[0].y);
        const float side = std::hypot(quad[3].x - quad[0].x, quad[3].y - quad[0].y);

        // Map back to original image coordinates
        DetectedBox box;
        box.score = score;
        box.detector_long_side = (std::max)(top, side);
        box.polygon.reserve(4);
        for (auto &pt : quad)
        {
            box.polygon.push_back({pt.x * ratio_w, pt.y * ratio_h});
        }
        results.push_back(std::move(box));
    }

    // Sort by y-coordinate of top-left point (reading order)
    std::sort(results.begin(), results.end(),
              [](const DetectedBox &a, const DetectedBox &b) { return a.polygon[0].y < b.polygon[0].y; });

    return results;
}

// ---------------------------------------------------------------------------
// Multi-scale detection merge (issue #386)
// ---------------------------------------------------------------------------

namespace
{

/// Axis-aligned bounds of a box's quad.
cv::Rect2f boundsOf(const DetectedBox &box)
{
    if (box.polygon.empty())
    {
        return {};
    }
    float x0 = box.polygon[0].x;
    float y0 = box.polygon[0].y;
    float x1 = x0;
    float y1 = y0;
    for (const auto &p : box.polygon)
    {
        x0 = (std::min)(x0, p.x);
        y0 = (std::min)(y0, p.y);
        x1 = (std::max)(x1, p.x);
        y1 = (std::max)(y1, p.y);
    }
    return {x0, y0, x1 - x0, y1 - y0};
}

/// Whether `inner`'s centre falls within `outer`'s bounds.
bool centreInside(const DetectedBox &outer, const DetectedBox &inner)
{
    if (inner.polygon.empty())
    {
        return false;
    }
    cv::Point2f centre{0.f, 0.f};
    for (const auto &p : inner.polygon)
    {
        centre += p;
    }
    centre /= static_cast<float>(inner.polygon.size());
    return boundsOf(outer).contains(centre);
}

/// How much of `inner` lies inside `outer`, as a fraction of `inner`'s area.
float overlapFraction(const DetectedBox &inner, const DetectedBox &outer)
{
    const cv::Rect2f a = boundsOf(inner);
    const cv::Rect2f b = boundsOf(outer);
    const float area = a.area();
    if (area <= 0.f)
    {
        return 0.f;
    }
    return (a & b).area() / area;
}

/// A rescued box supersedes a fine box this much of which lies under it.
constexpr float kSupersededOverlap = 0.5f;

bool isFragment(const DetectedBox &box)
{
    return box.detector_long_side < kFragmentLongSide;
}

} // namespace

std::size_t countFragments(const std::vector<DetectedBox> &boxes)
{
    return static_cast<std::size_t>(std::count_if(boxes.begin(), boxes.end(), isFragment));
}

std::vector<DetectedBox> mergeRescaledBoxes(const std::vector<DetectedBox> &fine,
                                            const std::vector<DetectedBox> &coarse)
{
    std::vector<const DetectedBox *> fragments;
    for (const auto &box : fine)
    {
        if (isFragment(box))
        {
            fragments.push_back(&box);
        }
    }

    std::vector<DetectedBox> rescued;
    for (const auto &candidate : coarse)
    {
        if (isFragment(candidate))
        {
            continue;
        }
        std::size_t covered = 0;
        for (const auto *fragment : fragments)
        {
            covered += centreInside(candidate, *fragment) ? 1u : 0u;
        }
        if (covered >= kFragmentsPerRescue)
        {
            rescued.push_back(candidate);
        }
    }

    if (rescued.empty())
    {
        return fine;
    }

    std::vector<DetectedBox> merged;
    merged.reserve(fine.size() + rescued.size());
    for (const auto &box : fine)
    {
        // A fragment goes only if a rescue accounts for it; a larger box —
        // half of a shattered glyph, say — goes when it is mostly covered.
        // Anything else is text the coarse pass had nothing to say about.
        const bool superseded = std::any_of(
            rescued.begin(), rescued.end(), [&box](const DetectedBox &r)
            { return isFragment(box) ? centreInside(r, box) : overlapFraction(box, r) >= kSupersededOverlap; });
        if (!superseded)
        {
            merged.push_back(box);
        }
    }
    merged.insert(merged.end(), rescued.begin(), rescued.end());

    std::sort(merged.begin(), merged.end(),
              [](const DetectedBox &a, const DetectedBox &b) { return a.polygon[0].y < b.polygon[0].y; });
    return merged;
}

// ---------------------------------------------------------------------------
// Recognition post-processing (CTC greedy decode)
// ---------------------------------------------------------------------------

RecResult recPostprocess(const float *output, int32_t seq_len, int32_t num_chars,
                         const std::vector<std::string> &dictionary)
{
    RecResult res;
    if (!output || seq_len <= 0 || num_chars <= 0)
    {
        return res;
    }

    // Issue #282: some exports ship without the final softmax. Argmax is
    // invariant under softmax, so only the confidence needs normalising —
    // detect logits from the first time step's value range (probabilities
    // live in [0,1]; logits have values above 1 and/or below 0).
    bool logits = false;
    {
        float lo = output[0];
        float hi = output[0];
        for (int32_t c = 1; c < num_chars; ++c)
        {
            lo = std::min(lo, output[c]);
            hi = std::max(hi, output[c]);
        }
        logits = hi > 1.001f || lo < -0.001f;
    }

    // Greedy decode: argmax at each time step
    std::vector<int32_t> indices;
    std::vector<float> confidences;
    int32_t prev_idx = 0; // blank

    for (int32_t t = 0; t < seq_len; ++t)
    {
        const float *probs = output + static_cast<std::ptrdiff_t>(t) * num_chars;

        // Find argmax
        int32_t best_idx = 0;
        float best_val = probs[0];
        for (int32_t c = 1; c < num_chars; ++c)
        {
            if (probs[c] > best_val)
            {
                best_val = probs[c];
                best_idx = c;
            }
        }

        // CTC: skip blank (0) and collapse repeats
        if (best_idx != 0 && best_idx != prev_idx)
        {
            float prob = best_val; // softmaxed export: value is the probability
            if (logits)
            {
                // Softmax probability of the argmax over this row.
                float sumExp = 0.f;
                for (int32_t c = 0; c < num_chars; ++c)
                {
                    sumExp += std::exp(probs[c] - best_val);
                }
                prob = 1.f / sumExp;
            }
            indices.push_back(best_idx);
            confidences.push_back(prob);
        }
        prev_idx = best_idx;
    }

    // Map indices to characters
    // Dictionary index 0 = blank, characters start at index 1
    // japan_dict.txt has characters starting from line 0 → dictionary[0] maps to index 1
    for (int32_t idx : indices)
    {
        int32_t dict_idx = idx - 1; // Offset by 1 (blank is index 0)
        if (dict_idx >= 0 && dict_idx < static_cast<int32_t>(dictionary.size()))
        {
            res.text += dictionary[static_cast<std::size_t>(dict_idx)];
        }
    }

    // Average confidence
    if (!confidences.empty())
    {
        float sum = std::accumulate(confidences.begin(), confidences.end(), 0.f);
        res.confidence = sum / static_cast<float>(confidences.size());
    }

    return res;
}

// ---------------------------------------------------------------------------
// Dictionary loading
// ---------------------------------------------------------------------------

std::vector<std::string> loadDictionary(const std::string &path)
{
    std::vector<std::string> dict;
    std::ifstream ifs(pathFromUtf8(path));
    if (!ifs.is_open())
    {
        LOG_ERROR("Failed to open character dictionary: {}", path);
        return dict;
    }

    std::string line;
    while (std::getline(ifs, line))
    {
        // Remove trailing \r if present
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        dict.push_back(line);
    }

    LOG_INFO("Loaded {} characters from {}", dict.size(), path);
    return dict;
}

float measureGlyphSize(const cv::Mat &lineCrop)
{
    if (lineCrop.empty() || lineCrop.rows < 4 || lineCrop.cols < 4)
    {
        return 0.f;
    }
    cv::Mat gray;
    if (lineCrop.channels() == 3)
    {
        cv::cvtColor(lineCrop, gray, cv::COLOR_BGR2GRAY);
    }
    else if (lineCrop.channels() == 4)
    {
        cv::cvtColor(lineCrop, gray, cv::COLOR_BGRA2GRAY);
    }
    else
    {
        gray = lineCrop;
    }
    cv::Mat ink;
    cv::threshold(gray, ink, 0, 255, cv::THRESH_BINARY | cv::THRESH_OTSU);
    // Text covers less of its box than the ground does, whichever is darker.
    if (static_cast<std::size_t>(cv::countNonZero(ink)) * 2 > ink.total())
    {
        cv::bitwise_not(ink, ink);
    }
    const int32_t minPerRow = std::max(2, ink.cols / 50);
    std::vector<int32_t> perRow(static_cast<std::size_t>(ink.rows), 0);
    for (int32_t r = 0; r < ink.rows; ++r)
    {
        const int32_t n = cv::countNonZero(ink.row(r));
        perRow[static_cast<std::size_t>(r)] = n >= minPerRow ? n : 0;
    }
    // Bands of ink rows, a gap of a few rows inside a glyph line allowed.
    const int32_t maxGap = std::max(1, ink.rows / 12);
    int32_t bestFirst = -1, bestLast = -1;
    int64_t bestWeight = 0;
    int32_t first = -1, last = -1, gap = 0;
    int64_t weight = 0;
    const auto close = [&]()
    {
        if (first >= 0 && weight > bestWeight)
        {
            bestFirst = first;
            bestLast = last;
            bestWeight = weight;
        }
        first = last = -1;
        weight = 0;
        gap = 0;
    };
    for (int32_t r = 0; r < ink.rows; ++r)
    {
        const int32_t n = perRow[static_cast<std::size_t>(r)];
        if (n > 0)
        {
            if (first < 0)
            {
                first = r;
            }
            last = r;
            weight += n;
            gap = 0;
        }
        else if (first >= 0 && ++gap > maxGap)
        {
            close();
        }
    }
    close();
    return bestFirst < 0 ? 0.f : static_cast<float>(bestLast - bestFirst + 1);
}

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
