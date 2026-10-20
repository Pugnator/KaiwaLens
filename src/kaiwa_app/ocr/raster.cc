/// @file raster.cc
/// @brief Polygon fill, elliptical dilation, masked mean. No OpenCV.

#include "raster.hh"

#include <cstdint>
#include <algorithm>
#include <array>
#include <cfloat>
#include <cmath>

namespace Kaiwa::OCR::Raster
{

namespace
{

/// Bresenham, clipped. Used to lay the polygon's own outline into the mask.
void drawEdge(Mask &mask, Geom::Point a, Geom::Point b, uint8_t value)
{
    int32_t dx = std::abs(b.x - a.x);
    int32_t dy = -std::abs(b.y - a.y);
    const int32_t sx = a.x < b.x ? 1 : -1;
    const int32_t sy = a.y < b.y ? 1 : -1;
    int32_t err = dx + dy;
    while (true)
    {
        if (a.x >= 0 && a.y >= 0 && a.x < mask.width && a.y < mask.height)
        {
            mask.at(a.x, a.y) = value;
        }
        if (a.x == b.x && a.y == b.y)
        {
            break;
        }
        const int32_t e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            a.x += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            a.y += sy;
        }
    }
}

/// std::lround of an interpolated value, clamped to a byte, without the
/// library call: three of those per pixel were most of a resize's time.
/// Taking the whole part off a value below 256 is exact, so a tie rounds
/// away from zero just as lround rounds it.
uint8_t roundToByte(double v)
{
    if (v <= 0.0)
    {
        return 0;
    }
    if (v >= 255.0)
    {
        return 255;
    }
    const auto whole = static_cast<int32_t>(v);
    return static_cast<uint8_t>(whole + (v - whole >= 0.5 ? 1 : 0));
}

} // namespace

Image toThreeChannel(const ImageView &src)
{
    if (src.empty())
    {
        return Image{};
    }
    Image out(src.width, src.height, 3);
    for (int32_t y = 0; y < src.height; ++y)
    {
        const uint8_t *in = src.row(y);
        uint8_t *dst = out.row(y);
        for (int32_t x = 0; x < src.width; ++x)
        {
            const uint8_t *p = in + static_cast<std::size_t>(x) * static_cast<std::size_t>(src.channels);
            if (src.channels == 1)
            {
                dst[0] = p[0];
                dst[1] = p[0];
                dst[2] = p[0];
            }
            else
            {
                // 3 or 4 channels: take the first three in order. The
                // fourth is alpha and the models never see it.
                dst[0] = p[0];
                dst[1] = p[1];
                dst[2] = p[2];
            }
            dst += 3;
        }
    }
    return out;
}

Image resizeBilinear(const ImageView &src, int32_t width, int32_t height)
{
    if (src.empty() || width <= 0 || height <= 0)
    {
        return Image{};
    }
    Image out(width, height, src.channels);
    const double sx = static_cast<double>(src.width) / width;
    const double sy = static_cast<double>(src.height) / height;
    const auto ch = static_cast<std::size_t>(src.channels);

    // Every row samples the same columns: their source offsets and weights
    // are worked out once.
    std::vector<std::size_t> col0(static_cast<std::size_t>(width));
    std::vector<std::size_t> col1(static_cast<std::size_t>(width));
    std::vector<double> colWeight(static_cast<std::size_t>(width));
    for (int32_t x = 0; x < width; ++x)
    {
        double fx = (x + 0.5) * sx - 0.5;
        if (fx < 0.0)
        {
            fx = 0.0;
        }
        int32_t x0 = static_cast<int32_t>(fx);
        if (x0 > src.width - 1)
        {
            x0 = src.width - 1;
        }
        const int32_t x1 = std::min(x0 + 1, src.width - 1);
        col0[static_cast<std::size_t>(x)] = static_cast<std::size_t>(x0) * ch;
        col1[static_cast<std::size_t>(x)] = static_cast<std::size_t>(x1) * ch;
        colWeight[static_cast<std::size_t>(x)] = fx - x0;
    }

    for (int32_t y = 0; y < height; ++y)
    {
        // OpenCV's convention, not `y * sy`. Half a source pixel of shift
        // over the image, which the detector's ratio mapping would carry
        // straight back into the box coordinates.
        double fy = (y + 0.5) * sy - 0.5;
        if (fy < 0.0)
        {
            fy = 0.0;
        }
        int32_t y0 = static_cast<int32_t>(fy);
        if (y0 > src.height - 1)
        {
            y0 = src.height - 1;
        }
        const int32_t y1 = std::min(y0 + 1, src.height - 1);
        const double wy = fy - y0;

        const uint8_t *r0 = src.row(y0);
        const uint8_t *r1 = src.row(y1);
        uint8_t *dst = out.row(y);

        for (int32_t x = 0; x < width; ++x)
        {
            const std::size_t i0 = col0[static_cast<std::size_t>(x)];
            const std::size_t i1 = col1[static_cast<std::size_t>(x)];
            const double wx = colWeight[static_cast<std::size_t>(x)];

            for (std::size_t c = 0; c < ch; ++c)
            {
                const double v00 = r0[i0 + c];
                const double v01 = r0[i1 + c];
                const double v10 = r1[i0 + c];
                const double v11 = r1[i1 + c];
                const double top = v00 + (v01 - v00) * wx;
                const double bottom = v10 + (v11 - v10) * wx;
                const double v = top + (bottom - top) * wy;
                dst[static_cast<std::size_t>(x) * ch + c] = roundToByte(v);
            }
        }
    }
    return out;
}

bool solvePerspective(const Geom::PointF from[4], const Geom::PointF to[4], Perspective &out)
{
    // Eight equations, one pair per point:
    //   a x + b y + c - g x u - h y u = u
    //   d x + e y + f - g x v - h y v = v
    double a[8][9] = {};
    for (int32_t i = 0; i < 4; ++i)
    {
        const double x = static_cast<double>(from[i].x);
        const double y = static_cast<double>(from[i].y);
        const double u = static_cast<double>(to[i].x);
        const double v = static_cast<double>(to[i].y);

        double *ru = a[i];
        ru[0] = x;
        ru[1] = y;
        ru[2] = 1.0;
        ru[6] = -x * u;
        ru[7] = -y * u;
        ru[8] = u;

        double *rv = a[i + 4];
        rv[3] = x;
        rv[4] = y;
        rv[5] = 1.0;
        rv[6] = -x * v;
        rv[7] = -y * v;
        rv[8] = v;
    }

    // Gaussian elimination, partial pivoting.
    for (int32_t col = 0; col < 8; ++col)
    {
        int32_t pivot = col;
        for (int32_t r = col + 1; r < 8; ++r)
        {
            if (std::abs(a[r][col]) > std::abs(a[pivot][col]))
            {
                pivot = r;
            }
        }
        if (std::abs(a[pivot][col]) < 1e-12)
        {
            // Singular: three of the points are collinear, or two are the
            // same. Say so rather than returning infinities.
            return false;
        }
        if (pivot != col)
        {
            for (int32_t c = col; c < 9; ++c)
            {
                std::swap(a[pivot][c], a[col][c]);
            }
        }
        const double inv = 1.0 / a[col][col];
        for (int32_t c = col; c < 9; ++c)
        {
            a[col][c] *= inv;
        }
        for (int32_t r = 0; r < 8; ++r)
        {
            if (r == col || std::abs(a[r][col]) < 1e-18)
            {
                continue;
            }
            const double factor = a[r][col];
            for (int32_t c = col; c < 9; ++c)
            {
                a[r][c] -= factor * a[col][c];
            }
        }
    }

    for (int32_t i = 0; i < 8; ++i)
    {
        out.m[i] = a[i][8];
    }
    return true;
}

Image warpPerspective(const ImageView &src, const Perspective &dstToSrc, int32_t width, int32_t height)
{
    if (src.empty() || width <= 0 || height <= 0)
    {
        return Image{};
    }
    Image out(width, height, src.channels);
    const auto ch = static_cast<std::size_t>(src.channels);
    const double *m = dstToSrc.m;

    for (int32_t y = 0; y < height; ++y)
    {
        uint8_t *dst = out.row(y);
        for (int32_t x = 0; x < width; ++x)
        {
            // Integer destination coordinates, which is warpPerspective's
            // convention. resizeBilinear's half-pixel offset does NOT
            // apply here, and using it would shift every crop.
            const double w = m[6] * x + m[7] * y + 1.0;
            const double inv = std::abs(w) > 1e-12 ? 1.0 / w : 0.0;
            const double fx = (m[0] * x + m[1] * y + m[2]) * inv;
            const double fy = (m[3] * x + m[4] * y + m[5]) * inv;

            // BORDER_REPLICATE: clamp rather than fade to black, because
            // black reads as a stroke to the recogniser.
            double cx = std::min(std::max(fx, 0.0), static_cast<double>(src.width - 1));
            double cy = std::min(std::max(fy, 0.0), static_cast<double>(src.height - 1));

            const int32_t x0 = static_cast<int32_t>(cx);
            const int32_t y0 = static_cast<int32_t>(cy);
            const int32_t x1 = std::min(x0 + 1, src.width - 1);
            const int32_t y1 = std::min(y0 + 1, src.height - 1);
            const double wx = cx - x0;
            const double wy = cy - y0;

            const uint8_t *r0 = src.row(y0);
            const uint8_t *r1 = src.row(y1);
            for (std::size_t c = 0; c < ch; ++c)
            {
                const double v00 = r0[static_cast<std::size_t>(x0) * ch + c];
                const double v01 = r0[static_cast<std::size_t>(x1) * ch + c];
                const double v10 = r1[static_cast<std::size_t>(x0) * ch + c];
                const double v11 = r1[static_cast<std::size_t>(x1) * ch + c];
                const double top = v00 + (v01 - v00) * wx;
                const double bottom = v10 + (v11 - v10) * wx;
                const double value = top + (bottom - top) * wy;
                dst[static_cast<std::size_t>(x) * ch + c] = roundToByte(value);
            }
        }
    }
    return out;
}

void fillPolygon(Mask &mask, const std::vector<Geom::Point> &polygon, uint8_t value)
{
    if (polygon.size() < 3 || mask.width <= 0 || mask.height <= 0)
    {
        return;
    }

    int32_t minY = polygon[0].y;
    int32_t maxY = polygon[0].y;
    for (const Geom::Point &p : polygon)
    {
        minY = std::min(minY, p.y);
        maxY = std::max(maxY, p.y);
    }
    minY = std::max(minY, 0);
    maxY = std::min(maxY, mask.height - 1);

    std::vector<float> crossings;
    const std::size_t n = polygon.size();

    for (int32_t y = minY; y <= maxY; ++y)
    {
        crossings.clear();
        // Sample at the pixel's centre. Sampling at its top-left edge puts
        // every horizontal boundary exactly on a vertex, which is the case
        // the even-odd rule handles worst.
        const float sy = static_cast<float>(y) + 0.5f;

        for (std::size_t i = 0; i < n; ++i)
        {
            const Geom::Point &a = polygon[i];
            const Geom::Point &b = polygon[(i + 1) % n];
            const float ay = static_cast<float>(a.y);
            const float by = static_cast<float>(b.y);
            // Half-open in y: a vertex on the scanline belongs to the edge
            // below it and not the one above, so it is counted once.
            if ((ay <= sy && by > sy) || (by <= sy && ay > sy))
            {
                const float t = (sy - ay) / (by - ay);
                crossings.push_back(static_cast<float>(a.x) + t * static_cast<float>(b.x - a.x));
            }
        }
        if (crossings.size() < 2)
        {
            continue;
        }
        std::sort(crossings.begin(), crossings.end());

        for (std::size_t i = 0; i + 1 < crossings.size(); i += 2)
        {
            int32_t x0 = static_cast<int32_t>(std::ceil(crossings[i] - 0.5f));
            int32_t x1 = static_cast<int32_t>(std::floor(crossings[i + 1] - 0.5f));
            x0 = std::max(x0, 0);
            x1 = std::min(x1, mask.width - 1);
            for (int32_t x = x0; x <= x1; ++x)
            {
                mask.at(x, y) = value;
            }
        }
    }

    // The outline, on top of the interior.
    //
    // A scanline fill samples at pixel centres, so it covers the pixels
    // strictly inside the shape and leaves the boundary ones out: a
    // polygon whose corners are (4,4) and (13,13) came back 9x9 where
    // cv::fillPoly gives 10x10. OpenCV treats the vertices as pixels that
    // are part of the shape, and so does the code that tuned against it,
    // so the edges are drawn rather than the convention argued with.
    for (std::size_t i = 0; i < n; ++i)
    {
        drawEdge(mask, polygon[i], polygon[(i + 1) % n], value);
    }
}

std::vector<uint8_t> ellipseKernel(int32_t size)
{
    if (size < 1)
    {
        size = 1;
    }
    std::vector<uint8_t> kernel(static_cast<std::size_t>(size) * static_cast<std::size_t>(size), 0);

    // cv::getStructuringElement(MORPH_ELLIPSE), transcribed. The shape is
    // not a definition of an ellipse, it is OpenCV's rasterisation of one,
    // and the detector's unclip ratio was tuned against that footprint -
    // so this reproduces it cell for cell rather than improving on it.
    const int32_t r = size / 2;
    const int32_t c = size / 2;
    const double invR2 = r != 0 ? 1.0 / (static_cast<double>(r) * r) : 0.0;

    for (int32_t i = 0; i < size; ++i)
    {
        int32_t j1 = 0;
        int32_t j2 = 0;
        const int32_t dy = i - r;
        if (std::abs(dy) <= r)
        {
            // std::lround, not a cast. OpenCV writes saturate_cast<int>
            // here and saturate_cast ROUNDS a double - it does not
            // truncate. Truncating drops the outermost column on every
            // other row, which at size 5 is four missing cells and at the
            // sizes the unclip step actually uses is a visibly thinner
            // ellipse.
            const int32_t dx = static_cast<int32_t>(
                std::lround(c * std::sqrt((static_cast<double>(r) * r - static_cast<double>(dy) * dy) * invR2)));
            j1 = std::max(c - dx, 0);
            j2 = std::min(c + dx + 1, size);
        }
        for (int32_t j = j1; j < j2; ++j)
        {
            kernel[static_cast<std::size_t>(i) * static_cast<std::size_t>(size) + static_cast<std::size_t>(j)] = 1;
        }
    }
    return kernel;
}

namespace
{

/// dilate() for the case the detector's unclip step always is: a mask of 0
/// and 255, and a kernel whose set cells form one run on each row, as an
/// ellipse's do. A kernel row then asks only whether its run's span of the
/// source row holds a 255, which a running count answers at once instead
/// of cell by cell; the unclip kernel reaches 121 cells across on large
/// text. The output is the general loop's, exactly. False, with @p mask
/// untouched, when the input is not of that shape.
bool dilateBinaryRuns(Mask &mask, const std::vector<uint8_t> &kernel, int32_t size)
{
    struct Run
    {
        int32_t first = 1;
        int32_t last = 0; ///< last < first: the row has no set cell.
    };
    std::vector<Run> runs(static_cast<std::size_t>(size));
    for (int32_t ky = 0; ky < size; ++ky)
    {
        const uint8_t *row = kernel.data() + static_cast<std::size_t>(ky) * static_cast<std::size_t>(size);
        Run &run = runs[static_cast<std::size_t>(ky)];
        for (int32_t kx = 0; kx < size; ++kx)
        {
            if (row[kx] == 0)
            {
                continue;
            }
            if (run.last >= run.first && kx != run.last + 1)
            {
                return false; // a second run on this row
            }
            if (run.last < run.first)
            {
                run.first = kx;
            }
            run.last = kx;
        }
    }
    if (std::any_of(mask.px.begin(), mask.px.end(), [](uint8_t v) { return v != 0 && v != 255; }))
    {
        return false;
    }

    const int32_t width = mask.width;
    const int32_t height = mask.height;
    const int32_t anchor = size / 2;
    // counts[y][x]: the 255s in row y left of column x.
    const std::size_t stride = static_cast<std::size_t>(width) + 1;
    std::vector<int32_t> counts(static_cast<std::size_t>(height) * stride, 0);
    for (int32_t y = 0; y < height; ++y)
    {
        int32_t *row = counts.data() + static_cast<std::size_t>(y) * stride;
        for (int32_t x = 0; x < width; ++x)
        {
            row[x + 1] = row[x] + (mask.at(x, y) != 0 ? 1 : 0);
        }
    }

    Mask out(width, height);
    for (int32_t y = 0; y < height; ++y)
    {
        for (int32_t x = 0; x < width; ++x)
        {
            for (int32_t ky = 0; ky < size; ++ky)
            {
                const Run &run = runs[static_cast<std::size_t>(ky)];
                const int32_t sy = y + ky - anchor;
                if (run.last < run.first || sy < 0 || sy >= height)
                {
                    continue;
                }
                const int32_t lo = (std::max)(0, x + run.first - anchor);
                const int32_t hi = (std::min)(width - 1, x + run.last - anchor);
                const int32_t *row = counts.data() + static_cast<std::size_t>(sy) * stride;
                if (lo <= hi && row[hi + 1] > row[lo])
                {
                    out.at(x, y) = 255;
                    break;
                }
            }
        }
    }
    mask.px.swap(out.px);
    return true;
}

} // namespace

void dilate(Mask &mask, const std::vector<uint8_t> &kernel, int32_t size)
{
    if (size < 1 || mask.width <= 0 || mask.height <= 0 ||
        kernel.size() < static_cast<std::size_t>(size) * static_cast<std::size_t>(size))
    {
        return;
    }
    if (dilateBinaryRuns(mask, kernel, size))
    {
        return;
    }

    const int32_t anchor = size / 2;
    Mask out(mask.width, mask.height);

    for (int32_t y = 0; y < mask.height; ++y)
    {
        for (int32_t x = 0; x < mask.width; ++x)
        {
            uint8_t best = 0;
            for (int32_t ky = 0; ky < size && best != 255; ++ky)
            {
                const int32_t sy = y + ky - anchor;
                if (sy < 0 || sy >= mask.height)
                {
                    continue; // outside is 0 for an unsigned dilation
                }
                for (int32_t kx = 0; kx < size; ++kx)
                {
                    if (kernel[static_cast<std::size_t>(ky) * static_cast<std::size_t>(size) +
                               static_cast<std::size_t>(kx)] == 0)
                    {
                        continue;
                    }
                    const int32_t sx = x + kx - anchor;
                    if (sx < 0 || sx >= mask.width)
                    {
                        continue;
                    }
                    best = std::max(best, mask.at(sx, sy));
                    if (best == 255)
                    {
                        break;
                    }
                }
            }
            out.at(x, y) = best;
        }
    }
    mask.px.swap(out.px);
}

float maskedMean(const float *values, int32_t width, int32_t height, int32_t stride, const Mask &mask)
{
    if (values == nullptr || width <= 0 || height <= 0)
    {
        return 0.0f;
    }
    double sum = 0.0;
    std::size_t count = 0;
    const int32_t w = std::min(width, mask.width);
    const int32_t h = std::min(height, mask.height);
    for (int32_t y = 0; y < h; ++y)
    {
        for (int32_t x = 0; x < w; ++x)
        {
            if (mask.at(x, y) != 0)
            {
                sum += static_cast<double>(values[static_cast<std::size_t>(y) * static_cast<std::size_t>(stride) +
                                                  static_cast<std::size_t>(x)]);
                ++count;
            }
        }
    }
    return count != 0 ? static_cast<float>(sum / static_cast<double>(count)) : 0.0f;
}

Image rotateQuarterCounterClockwise(const ImageView &src)
{
    if (src.empty())
    {
        return {};
    }
    // Destination is src.height wide and src.width tall.
    Image out(src.height, src.width, src.channels);
    const std::size_t channels = static_cast<std::size_t>(src.channels);
    for (int32_t y = 0; y < out.height; ++y)
    {
        uint8_t *dst = out.row(y);
        const int32_t sx = src.width - 1 - y;
        for (int32_t x = 0; x < out.width; ++x)
        {
            const uint8_t *from = src.row(x) + static_cast<std::size_t>(sx) * channels;
            std::copy(from, from + channels, dst + static_cast<std::size_t>(x) * channels);
        }
    }
    return out;
}

Mask toGray(const ImageView &src)
{
    if (src.empty())
    {
        return {};
    }
    Mask out(src.width, src.height);
    for (int32_t y = 0; y < src.height; ++y)
    {
        const uint8_t *from = src.row(y);
        for (int32_t x = 0; x < src.width; ++x)
        {
            const uint8_t *p = from + static_cast<std::size_t>(x) * static_cast<std::size_t>(src.channels);
            if (src.channels >= 3)
            {
                // OpenCV's fixed-point weights (imgproc's color.hpp:
                // B2Y 1868, G2Y 9617, R2Y 4899, shift 14), rounded by adding
                // half before the shift.
                const uint32_t y14 = static_cast<uint32_t>(p[0]) * 1868u + static_cast<uint32_t>(p[1]) * 9617u +
                                     static_cast<uint32_t>(p[2]) * 4899u + (1u << 13);
                out.at(x, y) = static_cast<uint8_t>(y14 >> 14);
            }
            else
            {
                out.at(x, y) = p[0];
            }
        }
    }
    return out;
}

uint8_t otsuThreshold(const Mask &gray)
{
    if (gray.px.empty())
    {
        return 0;
    }
    std::array<std::size_t, 256> hist{};
    for (const uint8_t v : gray.px)
    {
        ++hist[v];
    }
    // OpenCV's getThreshVal_Otsu_8u, step for step, quirks included: mu1 is
    // scaled by q1 before the guard, so a skipped level still moves it.
    const double scale = 1.0 / static_cast<double>(gray.px.size());
    double mu = 0.0;
    for (std::size_t i = 0; i < hist.size(); ++i)
    {
        mu += static_cast<double>(i) * static_cast<double>(hist[i]);
    }
    mu *= scale;
    double mu1 = 0.0;
    double q1 = 0.0;
    double maxSigma = 0.0;
    uint8_t maxVal = 0;
    for (std::size_t i = 0; i < hist.size(); ++i)
    {
        const double pI = static_cast<double>(hist[i]) * scale;
        mu1 *= q1;
        q1 += pI;
        const double q2 = 1.0 - q1;
        // FLT_EPSILON in a double comparison, as OpenCV has it.
        constexpr double kEpsilon = static_cast<double>(FLT_EPSILON);
        if ((std::min)(q1, q2) < kEpsilon || (std::max)(q1, q2) > 1.0 - kEpsilon)
        {
            continue;
        }
        mu1 = (mu1 + static_cast<double>(i) * pI) / q1;
        const double mu2 = (mu - q1 * mu1) / q2;
        const double sigma = q1 * q2 * (mu1 - mu2) * (mu1 - mu2);
        if (sigma > maxSigma)
        {
            maxSigma = sigma;
            maxVal = static_cast<uint8_t>(i);
        }
    }
    return maxVal;
}

} // namespace Kaiwa::OCR::Raster
