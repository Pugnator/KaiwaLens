#include <cstdint>
/// @file preprocess.cc
/// @brief Implementation of PaddleOCR pre-processing routines.

#ifdef KAIWA_HAS_PADDLEOCR

#include "preprocess.hh"
#include "ocr/raster.hh"
#include <algorithm>
#include <array>
#include <cmath>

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
    const int32_t h = img.height;
    const int32_t w = img.width;
    const std::size_t plane = static_cast<std::size_t>(h) * static_cast<std::size_t>(w);
    std::vector<float> out(c * plane);

    // A byte has 256 values: each channel's normalised value is looked up,
    // computed once by the same expression, not divided out per pixel.
    std::array<std::array<float, 256>, 3> table{};
    for (std::size_t ch = 0; ch < c; ++ch)
    {
        for (int32_t v = 0; v < 256; ++v)
        {
            table[ch][static_cast<std::size_t>(v)] = (static_cast<float>(v) / 255.f - mean[ch]) / std[ch];
        }
    }

    for (int32_t y = 0; y < h; ++y)
    {
        const uint8_t *row = img.row(y);
        const std::size_t rowStart = static_cast<std::size_t>(y) * static_cast<std::size_t>(w);
        for (int32_t x = 0; x < w; ++x)
        {
            // OpenCV stores BGR; PP-OCR expects RGB order in CHW
            const std::size_t at = rowStart + static_cast<std::size_t>(x);
            out[0 * plane + at] = table[0][row[x * 3 + 2]];
            out[1 * plane + at] = table[1][row[x * 3 + 1]];
            out[2 * plane + at] = table[2][row[x * 3 + 0]];
        }
    }
    return out;
}

DetPreResult detPreprocess(const Raster::ImageView &src, int32_t max_side)
{
    DetPreResult res;
    if (src.empty())
    {
        return res;
    }

    // A three-channel capture resizes straight from its own pixels; only
    // another layout is copied into three channels first.
    Raster::Image converted;
    if (src.channels != 3)
    {
        converted = Raster::toThreeChannel(src);
        if (converted.empty())
        {
            return res;
        }
    }
    const Raster::ImageView img = src.channels == 3 ? src : converted.view();

    int32_t h = img.height;
    int32_t w = img.width;

    // Scale so the longest side <= max_side
    float ratio = 1.f;
    if ((std::max)(h, w) > max_side)
    {
        ratio = static_cast<float>(max_side) / static_cast<float>((std::max)(h, w));
    }

    int32_t new_h = static_cast<int32_t>(std::round(static_cast<float>(h) * ratio));
    int32_t new_w = static_cast<int32_t>(std::round(static_cast<float>(w) * ratio));

    // Round to multiple of 32
    new_h = (std::max)(32, ((new_h + 31) / 32) * 32);
    new_w = (std::max)(32, ((new_w + 31) / 32) * 32);

    const Raster::Image resized = Raster::resizeBilinear(img, new_w, new_h);

    res.tensor = normalizeAndTranspose(resized, kDetMean, kDetStd);
    res.height = new_h;
    res.width = new_w;
    res.ratio_h = static_cast<float>(h) / static_cast<float>(new_h);
    res.ratio_w = static_cast<float>(w) / static_cast<float>(new_w);
    return res;
}

RecPreResult recPreprocess(const Raster::ImageView &src, int32_t rec_height, int32_t max_width)
{
    RecPreResult res;
    if (src.empty())
    {
        return res;
    }

    const Raster::Image img = Raster::toThreeChannel(src);
    if (img.empty())
    {
        return res;
    }

    // Resize to rec_height keeping aspect ratio.
    // PP-OCR rec model accepts dynamic width via DynamicDimension axes,
    // so we allow widths up to max_width without squashing the text.
    float aspect = static_cast<float>(img.width) / static_cast<float>(img.height);
    int32_t new_w = static_cast<int32_t>(std::ceil(static_cast<float>(rec_height) * aspect));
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

Raster::Image reflowVerticalText(const Raster::ImageView &column, bool turnSidewaysRuns)
{
    const auto fallback = [&]() { return Raster::rotateQuarterCounterClockwise(column); };
    if (column.empty() || column.channels != 3)
    {
        return fallback();
    }
    const auto gray = Raster::toGray(column);
    const auto threshold = Raster::otsuThreshold(gray);
    std::size_t dark = 0;
    for (const auto pixel : gray.px)
    {
        dark += pixel <= threshold;
    }
    // Support light text on dark backgrounds as well as black on white.
    const bool darkInk = dark <= gray.px.size() / 2;
    const auto ink = [&](int32_t x, int32_t y)
    {
        const bool below = gray.px[static_cast<std::size_t>(y) * static_cast<std::size_t>(column.width) +
                                   static_cast<std::size_t>(x)] <= threshold;
        return below == darkInk;
    };
    struct Span
    {
        int32_t top;
        int32_t bottom;
    };
    std::vector<Span> spans;
    for (int32_t y = 0; y < column.height;)
    {
        const auto hasInk = [&](int32_t row)
        {
            for (int32_t x = 0; x < column.width; ++x)
            {
                if (ink(x, row))
                {
                    return true;
                }
            }
            return false;
        };
        if (!hasInk(y))
        {
            ++y;
            continue;
        }
        const int32_t top = y++;
        while (y < column.height && hasInk(y))
        {
            ++y;
        }
        // Rejoin disconnected strokes of one glyph, not two full glyphs.
        // Measured on the model's column crops: gaps up to one eighth of
        // the column width split strokes, but their joined height fits a cell.
        const auto inkWidth = [&](int32_t start, int32_t stop)
        {
            int32_t left = column.width, right = -1;
            for (int32_t row = start; row < stop; ++row)
            {
                for (int32_t x = 0; x < column.width; ++x)
                {
                    if (ink(x, row))
                    {
                        left = std::min(left, x);
                        right = std::max(right, x);
                    }
                }
            }
            return right - left + 1;
        };
        // A small mark after a full glyph is a separate cell. Otherwise a
        // wider detector crop at higher scale rejoins punctuation to the last
        // sideways glyph and hides that glyph's orientation evidence.
        const bool separateMark = !spans.empty() && (spans.back().bottom - spans.back().top) * 2 > column.width &&
                                  (y - top) * 3 < column.width &&
                                  inkWidth(top, y) * 2 < inkWidth(spans.back().top, spans.back().bottom);
        if (!spans.empty() && !separateMark && top - spans.back().bottom <= std::max(1, column.width / 8) &&
            y - spans.back().top <= column.width)
        {
            spans.back().bottom = y;
        }
        else
        {
            spans.push_back({top, y});
        }
    }
    if (spans.size() < 2)
    {
        return fallback();
    }
    for (const auto &span : spans)
    {
        if (span.bottom - span.top > column.width)
        {
            return fallback(); // touching text cannot be cut safely into cells
        }
    }
    const int32_t cell = column.width;
    struct Bounds
    {
        int32_t left, right;
    };
    std::vector<Bounds> bounds;
    for (const auto &span : spans)
    {
        Bounds box{cell, -1};
        for (int32_t y = span.top; y < span.bottom; ++y)
        {
            for (int32_t x = 0; x < cell; ++x)
            {
                if (ink(x, y))
                {
                    box.left = std::min(box.left, x);
                    box.right = std::max(box.right, x);
                }
            }
        }
        bounds.push_back(box);
    }
    std::vector<Raster::Image> glyphs;
    int32_t lineWidth = 0;
    for (std::size_t i = 0; i < spans.size();)
    {
        std::size_t end = i + 1;
        int32_t wide = 0;
        const int32_t firstWidth = bounds[i].right - bounds[i].left + 1;
        if (turnSidewaysRuns && firstWidth * 2 > cell)
        {
            // A sideways run shares a baseline and glyph height (the column's
            // x extent). Require two wide row spans, not one small kana or a
            // long mark; retain a neighbouring tall glyph in the same run.
            for (std::size_t k = i; k < spans.size(); ++k)
            {
                const int32_t width = bounds[k].right - bounds[k].left + 1;
                if (std::abs(width - firstWidth) > std::max(2, firstWidth / 8) ||
                    std::abs(bounds[k].left - bounds[i].left) > std::max(2, cell / 8) ||
                    (k > i && spans[k].top - spans[k - 1].bottom > std::max(2, cell / 6)))
                {
                    break;
                }
                wide += width * 10 > (spans[k].bottom - spans[k].top) * 11;
                end = k + 1;
            }
        }
        const bool sideways = wide >= 2;
        if (!sideways)
        {
            end = i + 1;
        }
        int32_t left = bounds[i].left, right = bounds[i].right;
        for (std::size_t k = i + 1; k < end; ++k)
        {
            left = std::min(left, bounds[k].left);
            right = std::max(right, bounds[k].right);
        }
        const int32_t width = right - left + 1;
        const int32_t height = spans[end - 1].bottom - spans[i].top;
        Raster::Image glyph(width, height, 3);
        for (int32_t y = 0; y < height; ++y)
        {
            std::copy_n(column.row(spans[i].top + y) + left * 3, width * 3, glyph.row(y));
        }
        if (sideways || (width * 5 < height && height * 2 > cell))
        {
            glyph = Raster::rotateQuarterCounterClockwise(glyph.view());
        }
        lineWidth += std::max(cell, glyph.width);
        glyphs.push_back(std::move(glyph));
        i = end;
    }
    Raster::Image line(lineWidth, cell, 3);
    std::fill(line.px.begin(), line.px.end(), darkInk ? uint8_t{255} : uint8_t{0});
    int32_t offset = 0;
    for (const auto &glyph : glyphs)
    {
        const int32_t slot = std::max(cell, glyph.width);
        const int32_t dx = offset + (slot - glyph.width) / 2;
        const int32_t dy = (cell - glyph.height) / 2;
        for (int32_t y = 0; y < glyph.height; ++y)
        {
            std::copy_n(glyph.row(y), glyph.width * 3, line.row(dy + y) + dx * 3);
        }
        offset += slot;
    }
    return line;
}

Raster::Image cropTextRegion(const Raster::ImageView &src, const std::vector<Geom::PointF> &polygon, float end_margin)
{
    if (polygon.size() != 4 || src.empty())
    {
        return {};
    }

    // Detector output is untrusted. A corrupt ONNX result can contain NaN or
    // an enormous coordinate; converting that to int for an Image allocation
    // is undefined and can terminate the process inside the CRT.
    for (const auto &point : polygon)
    {
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || std::abs(point.x) > 1.0e6f ||
            std::abs(point.y) > 1.0e6f)
        {
            return {};
        }
    }

    // Order: top-left, top-right, bottom-right, bottom-left
    auto tl = polygon[0], tr = polygon[1], br = polygon[2], bl = polygon[3];
    if (end_margin > 0.f)
    {
        const auto extend = [end_margin](Geom::PointF &top, Geom::PointF &bottom)
        {
            const float length = std::hypot(bottom.x - top.x, bottom.y - top.y);
            if (length <= 0.f)
            {
                return;
            }
            const float dx = (bottom.x - top.x) * end_margin / length;
            const float dy = (bottom.y - top.y) * end_margin / length;
            top.x -= dx;
            top.y -= dy;
            bottom.x += dx;
            bottom.y += dy;
        };
        extend(tl, bl);
        extend(tr, br);
    }

    // std::pow(float, int) is double; the sides are kept as float.
    float top_w = static_cast<float>(std::sqrt(std::pow(tr.x - tl.x, 2) + std::pow(tr.y - tl.y, 2)));
    float bottom_w = static_cast<float>(std::sqrt(std::pow(br.x - bl.x, 2) + std::pow(br.y - bl.y, 2)));
    float left_h = static_cast<float>(std::sqrt(std::pow(bl.x - tl.x, 2) + std::pow(bl.y - tl.y, 2)));
    float right_h = static_cast<float>(std::sqrt(std::pow(br.x - tr.x, 2) + std::pow(br.y - tr.y, 2)));

    const float width = (std::max)(top_w, bottom_w);
    const float height = (std::max)(left_h, right_h);
    if (!std::isfinite(width) || !std::isfinite(height) || width > 8192.f || height > 8192.f)
    {
        return {};
    }
    int32_t dst_w = static_cast<int32_t>(width);
    int32_t dst_h = static_cast<int32_t>(height);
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

    return Raster::warpPerspective(src, toSrc, dst_w, dst_h);
}

} // namespace Kaiwa::OCR

#endif // KAIWA_HAS_PADDLEOCR
