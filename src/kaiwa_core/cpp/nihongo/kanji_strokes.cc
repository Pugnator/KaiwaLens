/**
 * @file kanji_strokes.cc
 * @brief SVG path parsing and bézier flattening for KanjiVG strokes (#194).
 */

#include "nihongo/kanji_strokes.hpp"

#include <cctype>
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
        if (std::isalpha(static_cast<unsigned char>(c)))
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
        while (pos_ < d_.size() && (d_[pos_] == ',' || std::isspace(static_cast<unsigned char>(d_[pos_]))))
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
                  int segments)
{
    for (int i = 1; i <= segments; ++i)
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

std::vector<StrokePoint> flattenSvgPath(std::string_view d, int segmentsPerCurve)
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
        else if (cmd == 'M')
        {
            // Implicit repetition of a moveto is a lineto per the SVG spec.
            // KanjiVG never produces one, and a lineto inside this alphabet
            // would mean the parser mis-read a curve — refuse.
            return {};
        }
        else if (cmd == 'm')
        {
            return {};
        }

        const bool relative = std::islower(static_cast<unsigned char>(cmd)) != 0;
        switch (std::toupper(static_cast<unsigned char>(cmd)))
        {
        case 'M':
        {
            const auto x = reader.number();
            const auto y = reader.number();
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
            const bool smooth = std::toupper(static_cast<unsigned char>(cmd)) == 'S';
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
                const auto y1 = reader.number();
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
                                           const std::vector<std::string> &strokeTypes, int segmentsPerCurve)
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

} // namespace Nihongo
