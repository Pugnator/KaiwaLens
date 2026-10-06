/**
 * @file kanji_strokes.cc
 * @brief SVG path parsing and bézier flattening for KanjiVG strokes (#194).
 */

#include "nihongo/kanji_strokes.hh"

#include <cstdint>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <optional>

namespace Nihongo
{
namespace
{
/// Incremental tokenizer over SVG path data. SVG allows numbers separated by
/// commas, whitespace, or nothing at all when the next starts with '-' or a
/// second '.', so "3.93-0.97" is two tokens and "0.5.5" is two as well.
class PathReader
{
  public:
    explicit PathReader(std::string_view d) : d_(d)
    {
    }

    /// Next command letter, or 0 at end of input. Does not consume digits —
    /// SVG repeats the previous command implicitly when numbers follow
    /// numbers, and KanjiVG relies on that for long polybéziers.
    char peekCommand()
    {
        skipSeparators();
        if (pos_ >= d_.size())
        {
            return 0;
        }
        const char c = d_[pos_];
        if (std::isalpha(static_cast<uint8_t>(c)))
        {
            return c;
        }
        return 0;
    }

    void consumeCommand()
    {
        ++pos_;
    }

    bool atEnd()
    {
        skipSeparators();
        return pos_ >= d_.size();
    }

    /// Parse one number. Fails (nullopt) on anything that is not a number,
    /// which the callers turn into a refusal for the whole path.
    std::optional<float> number()
    {
        skipSeparators();
        if (pos_ >= d_.size())
        {
            return std::nullopt;
        }

        const std::size_t start = pos_;
        if (d_[pos_] == '-' || d_[pos_] == '+')
        {
            ++pos_;
        }
        bool digits = false;
        bool dot = false;
        while (pos_ < d_.size())
        {
            const char c = d_[pos_];
            if (c >= '0' && c <= '9')
            {
                digits = true;
                ++pos_;
            }
            else if (c == '.' && !dot)
            {
                dot = true;
                ++pos_;
            }
            else
            {
                break;
            }
        }
        if (!digits)
        {
            pos_ = start;
            return std::nullopt;
        }
        // KanjiVG never uses exponent notation; not accepting it keeps the
        // grammar as small as the data.
        return std::strtof(std::string(d_.substr(start, pos_ - start)).c_str(), nullptr);
    }

  private:
    void skipSeparators()
    {
        while (pos_ < d_.size() && (d_[pos_] == ',' || std::isspace(static_cast<uint8_t>(d_[pos_]))))
        {
            ++pos_;
        }
    }

    std::string_view d_;
    std::size_t pos_ = 0;
};

/// Append the cubic (p0, c1, c2, p1) as @p segments straight lines. p0 is
/// already in the output, so emission starts at t = 1/segments.
void flattenCubic(std::vector<StrokePoint> &out, StrokePoint p0, StrokePoint c1, StrokePoint c2, StrokePoint p1,
                  int32_t segments)
{
    for (int32_t i = 1; i <= segments; ++i)
    {
        const float t = static_cast<float>(i) / static_cast<float>(segments);
        const float u = 1.0f - t;
        // De Casteljau, expanded: u³p0 + 3u²t·c1 + 3ut²·c2 + t³p1.
        const float b0 = u * u * u;
        const float b1 = 3.0f * u * u * t;
        const float b2 = 3.0f * u * t * t;
        const float b3 = t * t * t;
        out.push_back(
            StrokePoint{b0 * p0.x + b1 * c1.x + b2 * c2.x + b3 * p1.x, b0 * p0.y + b1 * c1.y + b2 * c2.y + b3 * p1.y});
    }
}
} // namespace

std::vector<StrokePoint> flattenSvgPath(std::string_view d, int32_t segmentsPerCurve)
{
    if (d.empty() || segmentsPerCurve < 1)
    {
        return {};
    }

    std::vector<StrokePoint> out;
    PathReader reader(d);

    StrokePoint cur{0.0f, 0.0f};
    // Reflection point for S/s: the second control of the previous curve,
    // valid only immediately after a C/c/S/s. SVG says an S with no such
    // predecessor uses the current point.
    StrokePoint prevControl2 = cur;
    bool prevWasCubic = false;

    char cmd = 0;
    bool first = true;
    while (!reader.atEnd())
    {
        if (const char next = reader.peekCommand(); next != 0)
        {
            cmd = next;
            reader.consumeCommand();
        }
        else if (cmd == 'M' || cmd == 'm')
        {
            // Implicit repetition of a moveto is a lineto per the SVG spec.
            // KanjiVG never produces one, and a lineto inside this alphabet
            // would mean the parser mis-read a curve — refuse.
            return {};
        }

        const bool relative = std::islower(static_cast<uint8_t>(cmd)) != 0;
        switch (std::toupper(static_cast<uint8_t>(cmd)))
        {
        case 'M':
        {
            const auto x = reader.number();
            const auto y = reader.number(); //-V656
            if (!x || !y)
            {
                return {};
            }
            cur = relative && !first ? StrokePoint{cur.x + *x, cur.y + *y} : StrokePoint{*x, *y};
            // KanjiVG strokes are single subpaths; a second explicit M would
            // start another pen-down, which is not one stroke any more.
            if (!out.empty())
            {
                return {};
            }
            out.push_back(cur);
            prevWasCubic = false;
            break;
        }
        case 'C':
        case 'S':
        {
            const bool smooth = std::toupper(static_cast<uint8_t>(cmd)) == 'S';
            StrokePoint c1;
            if (smooth)
            {
                // Reflect the previous curve's second control around the
                // current point; without a cubic predecessor, SVG defines the
                // control as the current point itself.
                c1 = prevWasCubic ? StrokePoint{2.0f * cur.x - prevControl2.x, 2.0f * cur.y - prevControl2.y} : cur;
            }
            else
            {
                const auto x1 = reader.number();
                const auto y1 = reader.number(); //-V656
                if (!x1 || !y1)
                {
                    return {};
                }
                c1 = relative ? StrokePoint{cur.x + *x1, cur.y + *y1} : StrokePoint{*x1, *y1};
            }
            const auto x2 = reader.number();
            const auto y2 = reader.number();
            const auto x = reader.number();
            const auto y = reader.number();
            if (!x2 || !y2 || !x || !y)
            {
                return {};
            }
            const StrokePoint c2 = relative ? StrokePoint{cur.x + *x2, cur.y + *y2} : StrokePoint{*x2, *y2};
            const StrokePoint end = relative ? StrokePoint{cur.x + *x, cur.y + *y} : StrokePoint{*x, *y};
            if (out.empty())
            {
                // A curve before any moveto has no start point.
                return {};
            }
            flattenCubic(out, cur, c1, c2, end, segmentsPerCurve);
            prevControl2 = c2;
            prevWasCubic = true;
            cur = end;
            break;
        }
        default:
            // Outside the verified KanjiVG alphabet {M,m,C,c,S,s}. A wrong
            // guess draws a wrong stroke; an empty result is visibly absent.
            return {};
        }
        first = false;
    }

    // A bare moveto is not a stroke.
    return out.size() >= 2 ? out : std::vector<StrokePoint>{};
}

std::vector<KanjiStroke> buildKanjiStrokes(const std::vector<std::string> &strokePaths,
                                           const std::vector<std::string> &strokeTypes, int32_t segmentsPerCurve)
{
    std::vector<KanjiStroke> strokes;
    strokes.reserve(strokePaths.size());
    for (std::size_t i = 0; i < strokePaths.size(); ++i)
    {
        auto points = flattenSvgPath(strokePaths[i], segmentsPerCurve);
        if (points.empty())
        {
            continue; // twelve good strokes and a visible gap beat nothing
        }
        KanjiStroke stroke;
        stroke.points = std::move(points);
        if (i < strokeTypes.size())
        {
            stroke.type = strokeTypes[i];
        }
        strokes.push_back(std::move(stroke));
    }
    return strokes;
}

namespace
{
float distanceToSegment(const StrokePoint &p, const StrokePoint &a, const StrokePoint &b)
{
    const float abx = b.x - a.x;
    const float aby = b.y - a.y;
    const float lenSq = abx * abx + aby * aby;
    float t = lenSq <= 0.0f ? 0.0f : ((p.x - a.x) * abx + (p.y - a.y) * aby) / lenSq;
    t = t < 0.0f ? 0.0f : (t > 1.0f ? 1.0f : t);
    const float dx = p.x - (a.x + abx * t);
    const float dy = p.y - (a.y + aby * t);
    return std::sqrt(dx * dx + dy * dy);
}

/// How far @p p is from the nearest stroke of all of them.
float clearanceFromStrokes(const StrokePoint &p, const std::vector<KanjiStroke> &strokes)
{
    float best = 1e9f;
    for (const auto &stroke : strokes)
    {
        const auto &pts = stroke.points;
        if (pts.size() == 1)
        {
            best = std::min(best, distanceToSegment(p, pts[0], pts[0]));
        }
        for (std::size_t i = 0; i + 1 < pts.size(); ++i)
        {
            best = std::min(best, distanceToSegment(p, pts[i], pts[i + 1]));
        }
    }
    return best;
}
} // namespace

std::vector<StrokePoint> placeStrokeNumbers(const std::vector<KanjiStroke> &strokes, float labelRadius)
{
    std::vector<StrokePoint> placed;
    placed.reserve(strokes.size());
    const float radius = std::max(labelRadius, 0.5f);
    // [H] KanjiVG's pen is 3 units wide: a label clears the ink by its own
    // radius plus half the pen and one unit of air.
    constexpr float kPenHalf = 1.5f;
    constexpr float kAir = 1.0f;
    constexpr int32_t kAngles = 24;
    constexpr float kPi = 3.14159265f;

    for (const auto &stroke : strokes)
    {
        if (stroke.points.empty())
        {
            placed.push_back({});
            continue;
        }
        const StrokePoint p0 = stroke.points.front();
        // Which way the pen sets off: towards the first point a few units
        // on, so a hooked start's first sample does not decide it.
        StrokePoint heading{0.0f, 0.0f};
        for (const auto &p : stroke.points)
        {
            const float dx = p.x - p0.x;
            const float dy = p.y - p0.y;
            if (dx * dx + dy * dy >= 9.0f)
            {
                const float len = std::sqrt(dx * dx + dy * dy);
                heading = {dx / len, dy / len};
                break;
            }
        }

        StrokePoint best = p0;
        float bestScore = -1e9f;
        // The least-covered spot seen, for when nothing near is clear.
        StrokePoint loose = p0;
        float looseClear = -1e9f;
        // The nearest ring first; a farther one only when nothing near is clear.
        for (const float ring : {1.0f, 1.5f, 2.2f})
        {
            const float reach = (radius + kPenHalf + kAir) * ring;
            for (int32_t a = 0; a < kAngles; ++a)
            {
                const float theta = 2.0f * kPi * static_cast<float>(a) / static_cast<float>(kAngles);
                const StrokePoint c{p0.x + reach * std::cos(theta), p0.y + reach * std::sin(theta)};
                // Inside the canvas, whole.
                if (c.x < radius || c.y < radius || c.x > kKanjiVgViewBox - radius || c.y > kKanjiVgViewBox - radius)
                {
                    continue;
                }
                float clear = clearanceFromStrokes(c, strokes) - radius - kPenHalf;
                for (const auto &other : placed)
                {
                    const float dx = c.x - other.x;
                    const float dy = c.y - other.y;
                    clear = std::min(clear, std::sqrt(dx * dx + dy * dy) - 2.0f * radius);
                }
                // Behind the pen: 1 straight behind, -1 on the stroke's way.
                const float behind = -((c.x - p0.x) * heading.x + (c.y - p0.y) * heading.y) / reach;
                // [H] Clear space counts until it is a label's width; past
                // that, being behind the start and near it decide.
                const float score = std::min(clear, radius) * 2.0f + behind * radius - (ring - 1.0f) * radius * 2.0f;
                if (clear > looseClear)
                {
                    looseClear = clear;
                    loose = c;
                }
                if (clear >= 0.0f && score > bestScore)
                {
                    bestScore = score;
                    best = c;
                }
            }
            if (bestScore > -1e9f)
            {
                break; // something clear on this ring
            }
        }
        if (bestScore <= -1e9f)
        {
            // Nowhere clear (a dense kanji at a large label): the spot that
            // covers the least ink - "straight behind the start", tried
            // first, put 食's 9 on its own neighbour's stroke.
            best =
                looseClear > -1e9f
                    ? loose
                    : StrokePoint{std::clamp(p0.x - heading.x * (radius + kPenHalf), radius, kKanjiVgViewBox - radius),
                                  std::clamp(p0.y - heading.y * (radius + kPenHalf), radius, kKanjiVgViewBox - radius)};
        }
        placed.push_back(best);
    }
    return placed;
}

std::vector<KanjiStroke> partialStrokes(const std::vector<KanjiStroke> &strokes, double strokesDone)
{
    if (strokes.empty() || !(strokesDone > 0.0)) // NaN and 0 draw nothing
    {
        return {};
    }
    const double total = static_cast<double>(strokes.size());
    const double done = strokesDone > total ? total : strokesDone;
    const auto whole = static_cast<std::size_t>(done);
    std::vector<KanjiStroke> out(strokes.begin(), strokes.begin() + static_cast<std::ptrdiff_t>(whole));
    const double fraction = done - static_cast<double>(whole);
    if (whole >= strokes.size() || fraction <= 0.0)
    {
        return out;
    }

    // The next stroke, cut at the fraction of its length.
    const KanjiStroke &next = strokes[whole];
    if (next.points.size() < 2)
    {
        return out;
    }
    double length = 0.0;
    for (std::size_t i = 1; i < next.points.size(); ++i)
    {
        length += std::hypot(static_cast<double>(next.points[i].x) - static_cast<double>(next.points[i - 1].x),
                             static_cast<double>(next.points[i].y) - static_cast<double>(next.points[i - 1].y));
    }
    KanjiStroke cut = next; // its type, and its points from the start
    cut.points.resize(1);
    double remaining = fraction * length;
    for (std::size_t i = 1; i < next.points.size() && remaining > 0.0; ++i)
    {
        const StrokePoint a = next.points[i - 1];
        const StrokePoint b = next.points[i];
        const double ax = static_cast<double>(a.x);
        const double ay = static_cast<double>(a.y);
        const double bx = static_cast<double>(b.x);
        const double by = static_cast<double>(b.y);
        const double segment = std::hypot(bx - ax, by - ay);
        if (segment <= remaining)
        {
            cut.points.push_back(b);
            remaining -= segment;
            continue;
        }
        const double t = remaining / segment;
        cut.points.push_back({static_cast<float>(ax + (bx - ax) * t), static_cast<float>(ay + (by - ay) * t)});
        remaining = 0.0;
    }
    out.push_back(std::move(cut));
    return out;
}

} // namespace Nihongo
