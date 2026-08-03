/// @file postprocess.cc
/// @brief Implementation of PaddleOCR post-processing (DB detection + CTC recognition).

#ifdef KAIWA_HAS_PADDLEOCR

#include "postprocess.hpp"
#include "path_utils.hpp"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <numeric>
#include <opencv2/imgproc.hpp>
#include "ocr/ocr_log.hpp"

namespace Kaiwa::OCR
{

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
        double area = std::abs(cv::contourArea(poly));
        double peri = polygonPerimeter(poly);
        if (peri < 1e-6)
            return poly;

        double offset = area * ratio / peri;

        // Use OpenCV's offset approach: dilate the filled polygon
        cv::Rect bbox = cv::boundingRect(poly);
        int pad = static_cast<int>(std::ceil(offset)) + 2;
        int w = bbox.width + 2 * pad;
        int h = bbox.height + 2 * pad;

        cv::Mat mask = cv::Mat::zeros(h, w, CV_8UC1);
        std::vector<cv::Point> shifted;
        shifted.reserve(poly.size());
        for (auto &p : poly)
        {
            shifted.emplace_back(p.x - bbox.x + pad, p.y - bbox.y + pad);
        }
        std::vector<std::vector<cv::Point>> contours = {shifted};
        cv::fillPoly(mask, contours, 255);

        // Dilate
        int ksize = static_cast<int>(std::ceil(offset * 2));
        if (ksize < 1)
            ksize = 1;
        if (ksize % 2 == 0)
            ksize += 1;
        cv::Mat kernel = cv::getStructuringElement(cv::MORPH_ELLIPSE, cv::Size(ksize, ksize));
        cv::dilate(mask, mask, kernel);

        // Find the expanded contour
        std::vector<std::vector<cv::Point>> expanded_contours;
        cv::findContours(mask, expanded_contours, cv::RETR_EXTERNAL, cv::CHAIN_APPROX_SIMPLE);
        if (expanded_contours.empty())
            return poly;

        // Take the largest contour
        auto &biggest = *std::max_element(expanded_contours.begin(), expanded_contours.end(),
                                          [](const auto &a, const auto &b)
                                          { return cv::contourArea(a) < cv::contourArea(b); });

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
        cv::RotatedRect rrect = cv::minAreaRect(contour);
        cv::Point2f pts[4];
        rrect.points(pts);

        // Order points: top-left, top-right, bottom-right, bottom-left
        std::vector<cv::Point2f> ordered(pts, pts + 4);
        // Sort by y first
        std::sort(ordered.begin(), ordered.end(),
                  [](const cv::Point2f &a, const cv::Point2f &b)
                  { return a.y < b.y; });
        // Top two points: left has smaller x
        if (ordered[0].x > ordered[1].x)
            std::swap(ordered[0], ordered[1]);
        // Bottom two points: left has smaller x
        if (ordered[2].x > ordered[3].x)
            std::swap(ordered[2], ordered[3]);

        return {ordered[0], ordered[1], ordered[3], ordered[2]};
    }

    // ---------------------------------------------------------------------------
    // Detection post-processing
    // ---------------------------------------------------------------------------

    std::vector<DetectedBox> detPostprocess(
        const float *output, int out_h, int out_w,
        float ratio_h, float ratio_w,
        float box_thresh, float unclip_ratio)
    {
        if (!output)
            return {};

        // Threshold the probability map to get binary mask
        constexpr float kBinThresh = 0.3f;
        cv::Mat bitmap(out_h, out_w, CV_8UC1);
        cv::Mat scoremap(out_h, out_w, CV_32FC1);

        for (int y = 0; y < out_h; ++y)
        {
            for (int x = 0; x < out_w; ++x)
            {
                float val = output[y * out_w + x];
                scoremap.at<float>(y, x) = val;
                bitmap.at<uint8_t>(y, x) = (val > kBinThresh) ? 255 : 0;
            }
        }

        // Find contours
        std::vector<std::vector<cv::Point>> contours;
        cv::findContours(bitmap, contours, cv::RETR_LIST, cv::CHAIN_APPROX_SIMPLE);

        // Process each contour
        constexpr int kMaxCandidates = 1000;
        constexpr float kMinArea = 3.f;

        std::vector<DetectedBox> results;
        int num = (std::min)(static_cast<int>(contours.size()), kMaxCandidates);

        for (int i = 0; i < num; ++i)
        {
            auto &contour = contours[i];
            if (contour.size() < 4)
                continue;

            float area = static_cast<float>(std::abs(cv::contourArea(contour)));
            if (area < kMinArea)
                continue;

            // Compute average score inside the contour
            cv::Rect bbox = cv::boundingRect(contour);
            bbox &= cv::Rect(0, 0, out_w, out_h); // Clamp to image
            if (bbox.width <= 0 || bbox.height <= 0)
                continue;

            cv::Mat mask = cv::Mat::zeros(bbox.height, bbox.width, CV_8UC1);
            std::vector<cv::Point> shifted;
            for (auto &p : contour)
                shifted.emplace_back(p.x - bbox.x, p.y - bbox.y);
            std::vector<std::vector<cv::Point>> sc = {shifted};
            cv::fillPoly(mask, sc, 255);

            cv::Mat roi = scoremap(bbox);
            float score = static_cast<float>(cv::mean(roi, mask)[0]);
            if (score < box_thresh)
                continue;

            // Expand the polygon
            auto expanded = unclipPolygon(contour, unclip_ratio);
            if (expanded.size() < 4)
                continue;

            // Get 4-point quad
            auto quad = getMinAreaQuad(expanded);

            // Map back to original image coordinates
            DetectedBox box;
            box.score = score;
            box.polygon.reserve(4);
            for (auto &pt : quad)
            {
                box.polygon.push_back({pt.x * ratio_w, pt.y * ratio_h});
            }
            results.push_back(std::move(box));
        }

        // Sort by y-coordinate of top-left point (reading order)
        std::sort(results.begin(), results.end(),
                  [](const DetectedBox &a, const DetectedBox &b)
                  {
                      return a.polygon[0].y < b.polygon[0].y;
                  });

        return results;
    }

    // ---------------------------------------------------------------------------
    // Recognition post-processing (CTC greedy decode)
    // ---------------------------------------------------------------------------

    RecResult recPostprocess(
        const float *output, int seq_len, int num_chars,
        const std::vector<std::string> &dictionary)
    {
        RecResult res;
        if (!output || seq_len <= 0 || num_chars <= 0)
            return res;

        // Issue #282: some exports ship without the final softmax. Argmax is
        // invariant under softmax, so only the confidence needs normalising —
        // detect logits from the first time step's value range (probabilities
        // live in [0,1]; logits have values above 1 and/or below 0).
        bool logits = false;
        {
            float lo = output[0];
            float hi = output[0];
            for (int c = 1; c < num_chars; ++c)
            {
                lo = std::min(lo, output[c]);
                hi = std::max(hi, output[c]);
            }
            logits = hi > 1.001f || lo < -0.001f;
        }

        // Greedy decode: argmax at each time step
        std::vector<int> indices;
        std::vector<float> confidences;
        int prev_idx = 0; // blank

        for (int t = 0; t < seq_len; ++t)
        {
            const float *probs = output + t * num_chars;

            // Find argmax
            int best_idx = 0;
            float best_val = probs[0];
            for (int c = 1; c < num_chars; ++c)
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
                    for (int c = 0; c < num_chars; ++c)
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
        for (int idx : indices)
        {
            int dict_idx = idx - 1; // Offset by 1 (blank is index 0)
            if (dict_idx >= 0 && dict_idx < static_cast<int>(dictionary.size()))
            {
                res.text += dictionary[dict_idx];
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
                line.pop_back();
            dict.push_back(line);
        }

        LOG_INFO("Loaded {} characters from {}", dict.size(), path);
        return dict;
    }

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
