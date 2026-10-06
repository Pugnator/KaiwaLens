/**
 * @file reading_strip.cc
 * @brief Placement, wrapping, the strip model and its log line (spec 022).
 */
#include "reading_strip.hh"

#include <cstdint>
#include <algorithm>
#include <string>

namespace KaiwaUI::Strip
{
namespace
{
float clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

/// Vertical overlap between two rectangles, in pixels. The strip's rule is
/// about rows on screen, so horizontal proximity is not overlap.
bool overlapsVertically(const Rect &a, const Rect &b)
{
    return a.y < b.y + b.h && b.y < a.y + a.h;
}
} // namespace

Placement placeStrip(const Rect &region, const Rect &screen, const Rect &desired, float maxHeightFraction)
{
    Placement out;

    // A screen with no area cannot be reasoned about; hand back the desired
    // size at the origin rather than dividing by nothing.
    if (screen.w <= 0.0f || screen.h <= 0.0f)
    {
        out.rect = desired;
        return out;
    }

    const float maxH = (std::max)(1.0f, screen.h * clamp(maxHeightFraction, 0.05f, 1.0f));
    Rect rect;
    rect.w = (std::min)((std::max)(desired.w, 1.0f), screen.w);
    rect.h = (std::min)((std::max)(desired.h, 1.0f), maxH);

    const float regionBottom = region.y + region.h;
    const float roomBelow = (screen.y + screen.h) - regionBottom;
    const float roomAbove = region.y - screen.y;

    // Below is the default: the eye leaves the subtitle downwards, and the
    // reference UX puts the strip there.
    if (roomBelow >= rect.h)
    {
        out.side = Side::Below; //-V1048
        rect.y = regionBottom;
    }
    else if (roomAbove >= rect.h)
    {
        out.side = Side::Above;
        rect.y = region.y - rect.h;
    }
    else
    {
        // Neither side fits: take the roomier one and let the clamp below
        // keep it on screen. It will overlap only when the region is taller
        // than the screen minus the strip, which is the "watched region is
        // the whole screen" edge case - and even then the strip sits at an
        // edge rather than in the middle of the subtitle.
        out.side = roomBelow >= roomAbove ? Side::Below : Side::Above;
        rect.y = out.side == Side::Below ? (screen.y + screen.h) - rect.h : screen.y;
    }

    // Centre on the region horizontally, then keep the whole strip on screen.
    rect.x = region.x + (region.w - rect.w) * 0.5f;
    rect.x = clamp(rect.x, screen.x, screen.x + screen.w - rect.w);
    rect.y = clamp(rect.y, screen.y, screen.y + screen.h - rect.h);

    // Last resort against covering what it reads: if clamping pushed the
    // strip back over the region, park it at the far edge of the roomier
    // side. Scenario 4 - the region at the bottom of the screen - is settled
    // above; this only catches the degenerate geometry.
    if (overlapsVertically(rect, region) && screen.h > rect.h)
    {
        if (roomAbove > roomBelow)
        {
            rect.y = clamp(region.y - rect.h, screen.y, screen.y + screen.h - rect.h);
            out.side = Side::Above;
        }
        else
        {
            rect.y = clamp(regionBottom, screen.y, screen.y + screen.h - rect.h);
            out.side = Side::Below;
        }
    }

    out.rect = rect;
    return out;
}

std::vector<Row> wrapTokens(const std::vector<float> &tokenWidths, float maxWidth, int32_t maxRows)
{
    std::vector<Row> rows;
    if (tokenWidths.empty() || maxRows < 1)
    {
        return rows;
    }
    const float limit = (std::max)(maxWidth, 0.0f);

    Row current;
    current.firstToken = 0; //-V1048
    current.endToken = 0;   //-V1048
    for (std::size_t i = 0; i < tokenWidths.size(); ++i)
    {
        const float w = (std::max)(0.0f, tokenWidths[i]);
        const bool empty = current.endToken == current.firstToken;
        if (!empty && current.width + w > limit)
        {
            rows.push_back(current);
            if (static_cast<int32_t>(rows.size()) >= maxRows)
            {
                // Out of rows. The remaining tokens are left out rather than
                // shrinking the text: an unreadable strip is worse than a
                // truncated one, and the log still carries the whole line.
                return rows;
            }
            current = Row{i, i, 0.0f};
        }
        current.endToken = i + 1;
        current.width += w;
    }
    if (current.endToken > current.firstToken)
    {
        rows.push_back(current);
    }
    return rows;
}

float wordSize(float glyphSize, float inkPerSize, float fallback)
{
    if (!(glyphSize > 0.0f) || !(inkPerSize > 0.0f) || !(fallback > 0.0f))
    {
        return fallback;
    }
    // Smaller than half the strip's own size is no longer comfortable to
    // read; larger than three times it, a title card would crowd the
    // screen. Assumptions of spec 036 the owner may change.
    return std::clamp(glyphSize / inkPerSize, fallback * 0.5f, fallback * 3.0f);
}

Line buildLine(const std::string &recognisedText, std::vector<Token> tokens, const FamiliarityRule &rule,
               const DistinctDaysFn &distinctDaysOf, const SavedFn &savedOf, const TranslationLine &translation)
{
    Line line;
    line.text = recognisedText;
    line.translation = translation;
    line.tokens = std::move(tokens);
    line.noWordsRecognised = line.tokens.empty();

    for (auto &t : line.tokens)
    {
        // A word the dictionary does not know carries no reading and is New:
        // "same kind" and "how well known" cannot be established for it, and
        // inventing either would be a guess on screen.
        if (t.entryId == 0)
        {
            t.reading.clear();
            t.distinctDays = 0;
            t.familiarity = Familiarity::New;
            continue;
        }
        const std::string &key = t.dictionaryForm.empty() ? t.surface : t.dictionaryForm;
        t.distinctDays = distinctDaysOf ? distinctDaysOf(key) : 0;
        t.familiarity = familiarityOf(t.distinctDays, savedOf && savedOf(key), rule);
    }
    return line;
}

std::string renderLogLine(const Line &line, const Placement &placement)
{
    std::string out = "strip text=\"" + line.text + "\"";
    out += placement.side == Side::Above ? " side=above" : " side=below";
    out += " rows=" + std::to_string(placement.rowCount);
    out += " tokens=[";
    for (std::size_t i = 0; i < line.tokens.size(); ++i)
    {
        const Token &t = line.tokens[i];
        if (i != 0)
        {
            out += " ";
        }
        out += t.surface;
        if (!t.reading.empty())
        {
            out += "(" + t.reading + ")";
        }
        // Both the state AND the count behind it: a colour that looks wrong
        // is either a bad rule or a bad count, and the log must say which.
        out += ":";
        out += familiarityName(t.familiarity);
        out += "/" + std::to_string(t.distinctDays) + "d";
    }
    out += "]";
    if (line.noWordsRecognised)
    {
        out += " no-words-recognised";
    }
    out += " translation=" + describeTranslation(line.translation);
    return out;
}

} // namespace KaiwaUI::Strip
