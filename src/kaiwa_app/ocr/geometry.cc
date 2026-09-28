/// @file geometry.cc
/// @brief Border following, hull, calipers. No OpenCV (spec 019).

#include "geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace Kaiwa::OCR::Geom
{

namespace
{

/// The 8 neighbours, COUNTER-CLOCKWISE from due east, with y increasing
/// downward. The order is the algorithm, not a convenience: Suzuki-Abe
/// searches this ring clockwise in one step and counter-clockwise in the
/// next, and swapping them silently traces the wrong side of the border.
constexpr int kDx[8] = {1, 1, 0, -1, -1, -1, 0, 1};
constexpr int kDy[8] = {0, -1, -1, -1, 0, 1, 1, 1};

/// A labelled copy of the image. Suzuki-Abe needs to write border numbers
/// into the pixels; cv::findContours writes them into the caller's image,
/// which is a documented surprise this avoids.
class Labelled
{
  public:
    explicit Labelled(const BinaryImage &src)
        : w_(src.width), h_(src.height), v_(static_cast<std::size_t>(w_) * static_cast<std::size_t>(h_), 0)
    {
        for (int y = 0; y < h_; ++y)
        {
            for (int x = 0; x < w_; ++x)
            {
                v_[idx(x, y)] = src.at(x, y) != 0 ? 1 : 0;
            }
        }
    }

    int at(int x, int y) const
    {
        if (x < 0 || y < 0 || x >= w_ || y >= h_)
        {
            return 0; // outside the frame is background
        }
        return v_[idx(x, y)];
    }

    void set(int x, int y, int value)
    {
        if (x < 0 || y < 0 || x >= w_ || y >= h_)
        {
            return;
        }
        v_[idx(x, y)] = value;
    }

    int width() const
    {
        return w_;
    }
    int height() const
    {
        return h_;
    }

  private:
    std::size_t idx(int x, int y) const
    {
        return static_cast<std::size_t>(y) * static_cast<std::size_t>(w_) + static_cast<std::size_t>(x);
    }

    int w_ = 0;
    int h_ = 0;
    std::vector<int> v_;
};

/// Collapse straight runs to their endpoints (CHAIN_APPROX_SIMPLE).
///
/// A point is kept when the direction changes at it. A 40x8 box goes from
/// 92 boundary pixels to 4 corners, which is the whole point: everything
/// downstream walks these lists.
std::vector<Point> compress(const std::vector<Point> &chain)
{
    if (chain.size() < 3)
    {
        return chain;
    }
    std::vector<Point> out;
    out.reserve(chain.size() / 4 + 4);
    const std::size_t n = chain.size();
    for (std::size_t i = 0; i < n; ++i)
    {
        const Point &prev = chain[(i + n - 1) % n];
        const Point &cur = chain[i];
        const Point &next = chain[(i + 1) % n];
        if (cur.x - prev.x != next.x - cur.x || cur.y - prev.y != next.y - cur.y)
        {
            out.push_back(cur);
        }
    }
    return out.empty() ? chain : out;
}

/// Which of the 8 directions points from @p from to @p to.
int directionOf(int fromX, int fromY, int toX, int toY)
{
    for (int i = 0; i < 8; ++i)
    {
        if (kDx[i] == toX - fromX && kDy[i] == toY - fromY)
        {
            return i;
        }
    }
    return 0;
}

/**
 * @brief Follow one border from its starting pixel (Suzuki-Abe algorithm 1).
 *
 * Written to the paper's steps rather than from memory, because the first
 * attempt was not and it found 85 regions where OpenCV found 11. Two
 * details carry the whole thing, and both were wrong:
 *
 *   - 3.1 searches CLOCKWISE, 3.3 searches COUNTER-CLOCKWISE. They are not
 *     interchangeable; the walk goes the wrong way round and never closes.
 *   - 3.4 marks a pixel NEGATIVE only when its right-hand neighbour was
 *     examined and found to be background DURING 3.3's scan. That negative
 *     is what stops the outer loop starting a second border on a pixel it
 *     has already traced, so approximating it by "the right neighbour is
 *     background" re-traces borders and multiplies the region count.
 */
std::vector<Point> followBorder(Labelled &img, int sx, int sy, int fromX, int fromY, int nbd)
{
    std::vector<Point> chain;

    // ── 3.1 clockwise from the entry direction, find the first neighbour
    const int entry = directionOf(sx, sy, fromX, fromY);
    int i1 = -1;
    for (int k = 1; k <= 8; ++k)
    {
        const int d = (entry - k + 16) % 8; // clockwise
        if (img.at(sx + kDx[d], sy + kDy[d]) != 0)
        {
            i1 = d;
            break;
        }
    }
    if (i1 < 0)
    {
        // An isolated pixel: a border of one point, and marked so the scan
        // does not pick it up again.
        img.set(sx, sy, -nbd);
        chain.push_back({sx, sy});
        return chain;
    }

    // ── 3.2
    int i2x = sx + kDx[i1];
    int i2y = sy + kDy[i1];
    const int i1x = i2x;
    const int i1y = i2y;
    int i3x = sx;
    int i3y = sy;

    const std::size_t guard = static_cast<std::size_t>(img.width()) * static_cast<std::size_t>(img.height()) * 4 + 16;

    while (true)
    {
        // ── 3.3 counter-clockwise from just past the arrival direction
        const int arrive = directionOf(i3x, i3y, i2x, i2y);
        int i4 = -1;
        bool rightWasExamined = false;
        for (int k = 1; k <= 8; ++k)
        {
            const int d = (arrive + k) % 8; // counter-clockwise
            if (d == 0 && img.at(i3x + 1, i3y) == 0)
            {
                // Direction 0 is due east. Passing over it and finding
                // background is exactly the condition 3.4 asks about.
                rightWasExamined = true;
            }
            if (img.at(i3x + kDx[d], i3y + kDy[d]) != 0)
            {
                i4 = d;
                break;
            }
        }

        // ── 3.4
        if (rightWasExamined)
        {
            img.set(i3x, i3y, -nbd);
        }
        else if (img.at(i3x, i3y) == 1)
        {
            img.set(i3x, i3y, nbd);
        }

        chain.push_back({i3x, i3y});

        if (i4 < 0)
        {
            break;
        }
        const int i4x = i3x + kDx[i4];
        const int i4y = i3y + kDy[i4];

        // ── 3.5 back at the start, about to retrace the first step
        if (i4x == sx && i4y == sy && i3x == i1x && i3y == i1y)
        {
            break;
        }
        i2x = i3x;
        i2y = i3y;
        i3x = i4x;
        i3y = i4y;
        if (chain.size() > guard)
        {
            break; // never loop forever on a pathological input
        }
    }

    return chain;
}

double cross(const Point &o, const Point &a, const Point &b)
{
    return static_cast<double>(a.x - o.x) * (b.y - o.y) - static_cast<double>(a.y - o.y) * (b.x - o.x);
}

} // namespace

std::vector<std::vector<Point>> findContours(const BinaryImage &image, Retrieval mode, Approximation approx)
{
    std::vector<std::vector<Point>> out;
    if (image.data == nullptr || image.width <= 0 || image.height <= 0)
    {
        return out;
    }

    Labelled img(image);
    int nbd = 1;

    for (int y = 0; y < image.height; ++y)
    {
        for (int x = 0; x < image.width; ++x)
        {
            const int cur = img.at(x, y);
            if (cur == 0)
            {
                continue;
            }

            // An OUTER border starts at a pixel that is still unlabelled and
            // has background to its left. A HOLE border starts at a labelled
            // or unlabelled foreground pixel with background to its right -
            // but never at one already marked negative, because a negative
            // label means this pixel has been the right-hand edge of a
            // border that was followed already.
            const bool outerStart = (cur == 1) && (img.at(x - 1, y) == 0);
            const bool holeStart = (cur >= 1) && (img.at(x + 1, y) == 0);

            if (!outerStart && !holeStart)
            {
                continue;
            }

            // A hole border is FOLLOWED even when the caller asked only for
            // outer ones, and then dropped. Following it is what labels its
            // pixels, and without those labels the inner edge of a hole
            // looks exactly like the left edge of a new region: a pixel
            // with background to its left. That is the whole of the 15
            // regions this found where OpenCV found 11.
            ++nbd;
            const int px = outerStart ? x - 1 : x + 1;
            std::vector<Point> chain = followBorder(img, x, y, px, y, nbd);
            if (chain.empty() || (mode == Retrieval::External && !outerStart))
            {
                continue;
            }
            out.push_back(approx == Approximation::Simple ? compress(chain) : std::move(chain));
        }
    }
    return out;
}

double contourArea(const std::vector<Point> &polygon)
{
    if (polygon.size() < 3)
    {
        return 0.0;
    }
    double sum = 0.0;
    const std::size_t n = polygon.size();
    for (std::size_t i = 0; i < n; ++i)
    {
        const Point &a = polygon[i];
        const Point &b = polygon[(i + 1) % n];
        sum += static_cast<double>(a.x) * b.y - static_cast<double>(b.x) * a.y;
    }
    return sum * 0.5;
}

Rect boundingRect(const std::vector<Point> &polygon)
{
    if (polygon.empty())
    {
        return Rect{};
    }
    int minX = polygon[0].x;
    int maxX = polygon[0].x;
    int minY = polygon[0].y;
    int maxY = polygon[0].y;
    for (const Point &p : polygon)
    {
        minX = std::min(minX, p.x);
        maxX = std::max(maxX, p.x);
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    // Inclusive of both endpoints, like cv::boundingRect: a single pixel is
    // a 1x1 rectangle, not a 0x0 one.
    return Rect{minX, minY, maxX - minX + 1, maxY - minY + 1};
}

std::vector<Point> convexHull(std::vector<Point> points)
{
    std::sort(points.begin(), points.end(),
              [](const Point &a, const Point &b) { return a.x != b.x ? a.x < b.x : a.y < b.y; });
    points.erase(std::unique(points.begin(), points.end()), points.end());
    const std::size_t n = points.size();
    if (n < 3)
    {
        return points;
    }

    // Andrew's monotone chain: lower hull then upper, each built by
    // discarding any point that makes a non-left turn.
    std::vector<Point> hull(2 * n);
    std::size_t k = 0;
    for (std::size_t i = 0; i < n; ++i)
    {
        while (k >= 2 && cross(hull[k - 2], hull[k - 1], points[i]) <= 0.0)
        {
            --k;
        }
        hull[k++] = points[i];
    }
    const std::size_t lower = k + 1;
    for (std::size_t i = n - 1; i > 0; --i)
    {
        while (k >= lower && cross(hull[k - 2], hull[k - 1], points[i - 1]) <= 0.0)
        {
            --k;
        }
        hull[k++] = points[i - 1];
    }
    hull.resize(k > 0 ? k - 1 : 0); // the first point is repeated at the end
    return hull;
}

Quad minAreaRect(const std::vector<Point> &points)
{
    Quad quad;
    if (points.empty())
    {
        return quad;
    }

    const std::vector<Point> hull = convexHull(points);
    if (hull.size() == 1)
    {
        for (PointF &c : quad.corner)
        {
            c = PointF{static_cast<float>(hull[0].x), static_cast<float>(hull[0].y)};
        }
        return quad;
    }
    if (hull.size() == 2)
    {
        const PointF a{static_cast<float>(hull[0].x), static_cast<float>(hull[0].y)};
        const PointF b{static_cast<float>(hull[1].x), static_cast<float>(hull[1].y)};
        quad.corner[0] = a;
        quad.corner[1] = b;
        quad.corner[2] = b;
        quad.corner[3] = a;
        return quad;
    }

    // Rotating calipers. The minimum-area enclosing rectangle always has a
    // side flush with a hull edge, so trying every edge is trying every
    // candidate - no search over angles, and no local minimum to fall into.
    double bestArea = std::numeric_limits<double>::max();
    const std::size_t n = hull.size();
    for (std::size_t i = 0; i < n; ++i)
    {
        const Point &p0 = hull[i];
        const Point &p1 = hull[(i + 1) % n];
        double ex = static_cast<double>(p1.x - p0.x);
        double ey = static_cast<double>(p1.y - p0.y);
        const double len = std::sqrt(ex * ex + ey * ey);
        if (len < 1e-9)
        {
            continue;
        }
        ex /= len;
        ey /= len;
        // The edge direction and its perpendicular are the rectangle's axes.
        const double nx = -ey;
        const double ny = ex;

        double minU = std::numeric_limits<double>::max();
        double maxU = std::numeric_limits<double>::lowest();
        double minV = std::numeric_limits<double>::max();
        double maxV = std::numeric_limits<double>::lowest();
        for (const Point &p : hull)
        {
            const double u = p.x * ex + p.y * ey;
            const double v = p.x * nx + p.y * ny;
            minU = std::min(minU, u);
            maxU = std::max(maxU, u);
            minV = std::min(minV, v);
            maxV = std::max(maxV, v);
        }
        const double area = (maxU - minU) * (maxV - minV);
        if (area < bestArea)
        {
            bestArea = area;
            const auto corner = [&](double u, double v)
            { return PointF{static_cast<float>(u * ex + v * nx), static_cast<float>(u * ey + v * ny)}; };
            quad.corner[0] = corner(minU, minV);
            quad.corner[1] = corner(maxU, minV);
            quad.corner[2] = corner(maxU, maxV);
            quad.corner[3] = corner(minU, maxV);
        }
    }
    return quad;
}

} // namespace Kaiwa::OCR::Geom
