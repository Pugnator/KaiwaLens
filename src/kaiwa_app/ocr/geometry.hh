/**
 * @file geometry.hh
 * @brief The four OpenCV operations the detector's post-processing is built
 *        on, written out (spec 019, step 2 — the decision gate).
 *
 * `postprocess.cc` turns a probability map into quadrilaterals using
 * `findContours`, `contourArea`, `boundingRect` and `minAreaRect`. Those four
 * are the reason OpenCV is in the tree: everything else the OCR path calls is
 * a few dozen lines each, and OpenCV costs ~22 MB in the shipped binary and a
 * 78 MB tarball at build time.
 *
 * This file is the experiment that decides whether it can go. Spec 019 is
 * explicit that `findContours` is the crux and that the honest outcome may be
 * "stop": option A already shipped and is fine, and a half-finished
 * replacement is worse than either endpoint.
 *
 * Nothing here includes OpenCV. The types are plain structs so the algorithms
 * can be tested against synthetic shapes whose answers are known by hand, and
 * separately against OpenCV itself while OpenCV is still present.
 *
 * ── The tolerance, stated before the code was written (SC-002) ───────────
 *
 * Bit-identical output is an explicit non-goal. Agreement on our fixtures is
 * the bar, and "agreement" means:
 *
 *   - contour COUNT is exact. A dropped or invented region is a failure, not
 *     a rounding difference.
 *   - contour AREA within 1% or 1.0 px², whichever is larger. The absolute
 *     floor matters: a 6 px² speck differing by 1 px² is 17%, and specks are
 *     discarded by the caller anyway.
 *   - BOUNDING BOX within 1 px on every edge.
 *   - MIN-AREA RECT corners within 1.5 px, after matching each corner to its
 *     nearest partner. A rectangle is the same rectangle whichever corner is
 *     listed first, and the angle is defined modulo 90°, so comparing the
 *     point SETS is the only comparison that means anything.
 *
 * 1.5 px is chosen against what it feeds: these corners become the crop the
 * recogniser reads, and a pixel or two of drift at a text box's edge changes
 * no glyph. A rotated or dropped box would, which is why those are exact.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace Kaiwa::OCR::Geom
{

struct Point
{
    int32_t x = 0;
    int32_t y = 0;

    friend bool operator==(const Point &a, const Point &b)
    {
        return a.x == b.x && a.y == b.y;
    }
};

struct PointF
{
    float x = 0.0f;
    float y = 0.0f;
};

struct Rect
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
};

/// A rotated rectangle, as its four corners. Deliberately NOT centre +
/// size + angle: every caller here immediately asks for the corners, and
/// the angle convention is the part of `cv::RotatedRect` that is easiest
/// to get subtly wrong.
struct Quad
{
    PointF corner[4];
};

/// A non-owning view of an 8-bit single-channel image. Non-zero is
/// foreground, which is what the detector's threshold produces.
struct BinaryImage
{
    const uint8_t *data = nullptr;
    int32_t width = 0;
    int32_t height = 0;
    int32_t stride = 0; ///< Bytes per row; equals width for a packed buffer.

    uint8_t at(int32_t x, int32_t y) const
    {
        return data[static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) + static_cast<std::size_t>(x)];
    }
};

/// Which borders to return.
enum class Retrieval
{
    External, ///< Outer borders only, holes dropped. cv::RETR_EXTERNAL.
    List      ///< Every border, outer and hole, flat. cv::RETR_LIST.
};

/// How much of the border to keep.
enum class Approximation
{
    None,  ///< Every boundary pixel. cv::CHAIN_APPROX_NONE.
    Simple ///< Collapse straight runs to their endpoints. cv::CHAIN_APPROX_SIMPLE.
};

/**
 * @brief Trace the borders of the foreground regions.
 *
 * Suzuki and Abe's border-following algorithm (1985), the same one OpenCV
 * implements, with 8-connected foreground and 4-connected background — the
 * pairing that makes a diagonal line one region rather than a row of specks.
 *
 * The input is READ-ONLY, which is the one visible difference from
 * `cv::findContours`: OpenCV scribbles its labels into the caller's image
 * and has had to document that ever since. The labelling here goes in a
 * private buffer.
 *
 * Contours are returned outermost-first in raster order of their starting
 * pixel. A one-pixel region is a contour with one point, not an error.
 */
std::vector<std::vector<Point>> findContours(const BinaryImage &image, Retrieval mode,
                                             Approximation approx = Approximation::Simple);

/**
 * @brief Signed area of a polygon, by the shoelace formula.
 *
 * Signed, like `cv::contourArea`, so the caller can tell winding direction;
 * every caller in this tree takes the absolute value. Fewer than three
 * points is zero area rather than an error.
 */
double contourArea(const std::vector<Point> &polygon);

/// The upright bounding box. Empty input yields an empty rect.
Rect boundingRect(const std::vector<Point> &polygon);

/**
 * @brief The smallest-area enclosing rectangle, at any angle.
 *
 * Convex hull by Andrew's monotone chain, then rotating calipers: the
 * minimum-area enclosing rectangle always has one side flush with a hull
 * edge, which turns a search over all angles into a walk over the hull.
 *
 * Degenerate input is clamped rather than rejected — a point yields a
 * zero-size quad at that point, two points a zero-height quad along them.
 * A subtitle at an odd moment must not be able to take the application
 * down, which is the same rule `placeStrip` follows.
 */
Quad minAreaRect(const std::vector<Point> &points);

/// The convex hull, counter-clockwise in image coordinates. Exposed because
/// it is independently testable, and because a wrong hull is the most
/// likely way for minAreaRect to be wrong.
std::vector<Point> convexHull(std::vector<Point> points);

} // namespace Kaiwa::OCR::Geom
