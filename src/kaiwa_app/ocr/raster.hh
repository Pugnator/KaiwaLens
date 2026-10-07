/**
 * @file raster.hh
 * @brief The pixel operations the OCR path needs (spec 019, step 3).
 *
 * `geometry.hh` covers polygons. This covers buffers: converting a capture
 * to three channels, resizing it, filling a polygon into a mask, growing
 * that mask, and averaging under it. Together they are everything the OCR
 * path asks OpenCV for except the perspective warp and the PNG codec.
 *
 * Six operations, written for this use and no other. A general-purpose
 * image library is an explicit non-goal of the spec, and the reason OpenCV
 * is being removed is that this tree needs about fifteen operations and pays
 * for several thousand.
 *
 * Where OpenCV's behaviour is a choice rather than a definition — the shape
 * of an elliptical kernel, what lies outside the image during a dilation —
 * this file reproduces OpenCV's choice deliberately, and says so at the
 * point where it does. Those are the places a silent difference would show
 * up as a slightly wrong box, which is spec 019's named risk.
 */
#pragma once

#include <cstdint>
#include <vector>

#include "geometry.hh"

namespace Kaiwa::OCR::Raster
{

/// A read-only view of an interleaved 8-bit image. Non-owning, so reading
/// from whatever the caller already has costs nothing.
struct ImageView
{
    const uint8_t *data = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    int32_t channels = 0;
    int32_t stride = 0; ///< Bytes per row.

    const uint8_t *row(int32_t y) const
    {
        return data + static_cast<std::size_t>(y) * static_cast<std::size_t>(stride);
    }
    bool empty() const
    {
        return data == nullptr || width <= 0 || height <= 0 || channels <= 0;
    }
};

/// An interleaved 8-bit image this module owns.
struct Image
{
    std::vector<uint8_t> px;
    int32_t width = 0;
    int32_t height = 0;
    int32_t channels = 0;

    Image() = default;
    Image(int32_t w, int32_t h, int32_t c)
        : px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * static_cast<std::size_t>(c), 0), width(w),
          height(h), channels(c)
    {
    }

    uint8_t *row(int32_t y)
    {
        return px.data() +
               static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * static_cast<std::size_t>(channels);
    }
    const uint8_t *row(int32_t y) const
    {
        return px.data() +
               static_cast<std::size_t>(y) * static_cast<std::size_t>(width) * static_cast<std::size_t>(channels);
    }
    ImageView view() const
    {
        return ImageView{px.data(), width, height, channels, width * channels};
    }
    bool empty() const
    {
        return px.empty();
    }
};

/**
 * @brief Convert to three interleaved channels.
 *
 * Four channels in: the fourth is dropped. One channel in: it is copied
 * across all three. Three channels in: a straight copy, which the caller
 * could skip but which keeps one return type.
 *
 * Deliberately NOT a colour-space conversion. The captures here are BGRA or
 * grey, the models want three channels in the same order, and
 * `cv::COLOR_BGRA2BGR` is a channel drop rather than any arithmetic. Naming
 * it for what it does stops somebody later assuming a matrix that is not
 * there.
 */
Image toThreeChannel(const ImageView &src);

/**
 * @brief Bilinear resize.
 *
 * Samples at `(dst + 0.5) * scale - 0.5`, which is OpenCV's convention and
 * not the naive `dst * scale`. The difference is half a source pixel of
 * shift over the whole image — invisible in a thumbnail and not invisible to
 * a detector whose output is mapped back through the same ratio.
 *
 * Edge coordinates are clamped, matching OpenCV's replicated border.
 */
Image resizeBilinear(const ImageView &src, int32_t width, int32_t height);

/**
 * @brief A projective map, as its eight free coefficients.
 *
 * `x' = (m0 x + m1 y + m2) / (m6 x + m7 y + 1)`
 * `y' = (m3 x + m4 y + m5) / (m6 x + m7 y + 1)`
 *
 * The ninth coefficient is fixed at 1, which is what makes eight point
 * coordinates enough to determine it.
 */
struct Perspective
{
    double m[8] = {1, 0, 0, 0, 1, 0, 0, 0};
};

/**
 * @brief Solve the projective map taking @p from onto @p to.
 *
 * Four point pairs give eight equations in the eight unknowns; solved by
 * Gaussian elimination with partial pivoting.
 *
 * @return false when the points are degenerate — three collinear, or two
 * coincident — which leaves the system singular. The caller gets a clear
 * answer rather than a matrix full of infinities.
 */
bool solvePerspective(const Geom::PointF from[4], const Geom::PointF to[4], Perspective &out);

/**
 * @brief Sample @p src through @p dstToSrc into a @p width by @p height image.
 *
 * Note the direction: the map given here goes from DESTINATION coordinates
 * back to source ones, because that is the direction a resampler walks.
 * `cv::warpPerspective` takes the forward map and inverts it internally;
 * solving the reverse map directly is the same thing with one fewer step
 * that can lose precision.
 *
 * Destination pixels are sampled at integer coordinates, matching OpenCV
 * here — unlike `resizeBilinear`, which has a half-pixel offset. The two
 * conventions are OpenCV's, not a choice, and they genuinely differ.
 *
 * Out-of-range source coordinates are clamped to the edge, which is
 * `BORDER_REPLICATE`: a text crop that runs a pixel off the capture should
 * repeat the edge rather than fade to black, because black reads as a
 * stroke.
 */
Image warpPerspective(const ImageView &src, const Perspective &dstToSrc, int32_t width, int32_t height);

/// An 8-bit single-channel image this module owns and writes into.
struct Mask
{
    std::vector<uint8_t> px;
    int32_t width = 0;
    int32_t height = 0;

    Mask() = default;
    Mask(int32_t w, int32_t h) : px(static_cast<std::size_t>(w) * static_cast<std::size_t>(h), 0), width(w), height(h)
    {
    }

    uint8_t &at(int32_t x, int32_t y)
    {
        return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }
    uint8_t at(int32_t x, int32_t y) const
    {
        return px[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
    }

    Geom::BinaryImage view() const
    {
        return Geom::BinaryImage{px.data(), width, height, width};
    }
};

/**
 * @brief Fill a polygon into @p mask with @p value.
 *
 * Scanline fill, sampling each row at its pixel centre, with the even-odd
 * rule. Edges are treated as half-open in y — a vertex exactly on a scanline
 * is counted once, not twice — which is what stops a horizontal edge
 * painting a double-width stripe.
 *
 * Fewer than three points fills nothing. Points outside the mask are clipped
 * rather than rejected: the caller shifts polygons into a local frame and
 * rounding can put a vertex a pixel outside it.
 */
void fillPolygon(Mask &mask, const std::vector<Geom::Point> &polygon, uint8_t value = 255);

/**
 * @brief An elliptical structuring element, @p size by @p size.
 *
 * Reproduces `cv::getStructuringElement(MORPH_ELLIPSE, ...)` exactly,
 * including its integer truncation. The shape is not a definition of an
 * ellipse, it is OpenCV's rasterisation of one, and the detector's unclip
 * step was tuned against that shape — so "a better ellipse" here would be a
 * behaviour change wearing an improvement's clothes.
 */
std::vector<uint8_t> ellipseKernel(int32_t size);

/**
 * @brief Grow @p mask by @p kernel, in place.
 *
 * Grey dilation: each output pixel is the maximum over the kernel's
 * footprint, anchored at its centre. Outside the image counts as 0, which is
 * what `cv::dilate` does at a BORDER_CONSTANT edge for an unsigned image.
 *
 * An even @p size has no true centre; the anchor goes to `size / 2`, matching
 * OpenCV. Callers here always pass an odd size.
 */
void dilate(Mask &mask, const std::vector<uint8_t> &kernel, int32_t size);

/**
 * @brief Mean of @p values where @p mask is non-zero.
 *
 * @param values  Row-major, @p width by @p height.
 * @param stride  Elements per row of @p values, for a view into a larger
 *                buffer.
 *
 * Zero when nothing is masked in — `cv::mean` returns zero there too, and
 * the caller compares the result against a threshold, so a NaN would be a
 * box that neither passes nor fails.
 */
float maskedMean(const float *values, int32_t width, int32_t height, int32_t stride, const Mask &mask);

/**
 * @brief @p src turned a quarter turn counter-clockwise.
 *
 * What a vertical column is turned by before it is read as a line (#399):
 * the destination is @p src's height wide and its width tall, and its pixel
 * (x, y) is the source's (width - 1 - y, x). `cv::rotate` with
 * ROTATE_90_COUNTERCLOCKWISE, which this replaced, is a transpose and a
 * vertical flip; this is the same map in one pass.
 */
Image rotateQuarterCounterClockwise(const ImageView &src);

/**
 * @brief One channel of brightness, as `cv::cvtColor`'s BGR2GRAY gives it.
 *
 * `(B*1868 + G*9617 + R*4899 + 8192) >> 14`: the 0.114 / 0.587 / 0.299
 * weights in OpenCV's 14-bit fixed point, rounded the same way, so a
 * threshold over the result finds the same ink. A fourth channel is
 * ignored; one channel is copied.
 */
Mask toGray(const ImageView &src);

/**
 * @brief Otsu's threshold for @p gray, as `cv::threshold`'s THRESH_OTSU
 * computes it.
 *
 * The level that maximises the between-class variance over the 256-bin
 * histogram, the first such level on a tie, with OpenCV's guard skipping
 * a split that leaves either class (near) empty. A pixel is above the
 * threshold when it is strictly greater. Zero for a one-tone image, which
 * is what OpenCV answers there too.
 */
uint8_t otsuThreshold(const Mask &gray);

} // namespace Kaiwa::OCR::Raster
