/// @file lens_layout.cc
/// @brief Spec 068 research R6.

#include "screen_text/lens_layout.hh"

#include <algorithm>
#include <limits>

namespace Kaiwa::ScreenText
{

namespace
{

/// The space free of other text beyond @p line's glyphs: above a row, to the
/// right of a column (where its readings go), and below a row (where pattern
/// names go). Another line counts when it overlaps @p line across.
struct Room
{
    float before = 0.0f; ///< above a row / right of a column
    float after = 0.0f;  ///< below a row
};

bool overlapsAcross(const CacheLine &a, const CacheLine &b)
{
    if (a.vertical)
    {
        return a.bounds.y < b.bounds.y + b.bounds.height && b.bounds.y < a.bounds.y + a.bounds.height;
    }
    return a.bounds.x < b.bounds.x + b.bounds.width && b.bounds.x < a.bounds.x + a.bounds.width;
}

Room roomAround(const CacheLine &line, const std::vector<const CacheLine *> &lines, const Rect &monitor)
{
    const auto [g0, g1] = glyphBand(line);
    Room room;
    if (line.vertical)
    {
        float right = static_cast<float>(monitor.x + monitor.width);
        for (const CacheLine *other : lines)
        {
            if (other == &line || !other->vertical || !overlapsAcross(line, *other))
            {
                continue;
            }
            const auto [o0, o1] = glyphBand(*other);
            if (o0 >= g1)
            {
                right = std::min(right, o0);
            }
        }
        room.before = right - g1;
        room.after = 0.0f;
        return room;
    }
    float above = static_cast<float>(monitor.y);
    float below = static_cast<float>(monitor.y + monitor.height);
    for (const CacheLine *other : lines)
    {
        if (other == &line || other->vertical || !overlapsAcross(line, *other))
        {
            continue;
        }
        const auto [o0, o1] = glyphBand(*other);
        if (o1 <= g0)
        {
            above = std::max(above, o1);
        }
        else if (o0 >= g1)
        {
            below = std::min(below, o0);
        }
    }
    room.before = g0 - above;
    room.after = below - g1;
    return room;
}

Tone toneOf(WordKnown known)
{
    switch (known)
    {
    case WordKnown::New:
        return Tone::New;
    case WordKnown::Learning:
        return Tone::Learning;
    case WordKnown::Known:
        return Tone::Known;
    }
    return Tone::New;
}

} // namespace

std::size_t codePointCount(const std::string &text)
{
    std::size_t n = 0;
    for (const char c : text)
    {
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
        {
            ++n;
        }
    }
    return n;
}

std::pair<float, float> charExtent(const CacheLine &line, std::size_t cp)
{
    const std::size_t n = std::max<std::size_t>(1, codePointCount(line.text));
    cp = std::min(cp, n - 1);
    float start = static_cast<float>(cp) / static_cast<float>(n);
    float end = static_cast<float>(cp + 1) / static_cast<float>(n);
    if (line.spans.size() == n)
    {
        start = line.spans[cp].start;
        end = line.spans[cp].end;
    }
    if (line.vertical)
    {
        const float y = static_cast<float>(line.bounds.y);
        const float h = static_cast<float>(line.bounds.height);
        return {y + start * h, y + end * h};
    }
    const float x = static_cast<float>(line.bounds.x);
    const float w = static_cast<float>(line.bounds.width);
    return {x + start * w, x + end * w};
}

std::pair<float, float> glyphBand(const CacheLine &line)
{
    const float across = static_cast<float>(line.vertical ? line.bounds.width : line.bounds.height);
    const float origin = static_cast<float>(line.vertical ? line.bounds.x : line.bounds.y);
    const float glyph = line.glyphSize > 0.0f ? std::min(line.glyphSize, across) : across * 0.75f;
    const float centre = origin + across * 0.5f;
    return {centre - glyph * 0.5f, centre + glyph * 0.5f};
}

LensFrame layoutLens(const Rect &monitor, const std::vector<const CacheLine *> &lines,
                     const std::unordered_map<uint64_t, AnnotatedLine> &annotations, const LayerChoice &layers,
                     uint64_t hoveredLine, std::size_t hoveredCp, const LensMetrics &metrics)
{
    LensFrame frame;
    frame.monitor = monitor;
    for (const CacheLine *line : lines)
    {
        if (line == nullptr || line->state != LineState::Current)
        {
            continue; // marks never describe text that is no longer there (FR-004)
        }
        const auto found = annotations.find(line->id);
        if (found == annotations.end() || found->second.text != line->text)
        {
            continue;
        }
        const AnnotatedLine &ann = found->second;
        const auto [g0, g1] = glyphBand(*line);
        const float glyph = g1 - g0;
        const Room room = roomAround(*line, lines, monitor);
        const auto runOf = [&](std::size_t begin, std::size_t end)
        {
            const float a = charExtent(*line, begin).first;
            const float b = charExtent(*line, end > begin ? end - 1 : begin).second;
            return std::pair<float, float>{a, b};
        };

        // Readings over the kanji, shrunk into the room there is, or left out
        // for this line rather than over the line above (FR-013).
        float readingTop = g0;
        // Clear of the glyphs' highest strokes, which the measured band leaves
        // out as it does the lowest (decision log 019, the underline's gap):
        // never more than a third of the way to the line before.
        const float overGap = std::max(1.0f, std::min(glyph * metrics.overGap, room.before / 3.0f));
        if (layers.furigana)
        {
            float px = glyph * metrics.readingScale;
            const float band = 1.1f;
            if (room.before - overGap < px * band)
            {
                px = (room.before - overGap) / band;
            }
            if (px * metrics.pixelsPerUnit >= metrics.minReading)
            {
                for (const WordMark &word : ann.words)
                {
                    if (layers.hideKnownReadings && word.known == WordKnown::Known)
                    {
                        continue;
                    }
                    for (const RubyRun &run : word.ruby)
                    {
                        if (run.reading.empty() || run.endCp <= run.beginCp)
                        {
                            continue;
                        }
                        const auto [a, b] = runOf(run.beginCp, run.endCp);
                        DrawnMark mark;
                        mark.kind = MarkKind::Reading;
                        mark.size = px;
                        mark.text = run.reading;
                        if (line->vertical)
                        {
                            mark.vertical = true;
                            mark.x0 = g1 + overGap;
                            mark.x1 = mark.x0 + px * band;
                            mark.y0 = a;
                            mark.y1 = b;
                        }
                        else
                        {
                            mark.x0 = a;
                            mark.x1 = b;
                            mark.y1 = g0 - overGap;
                            mark.y0 = mark.y1 - px * band;
                            readingTop = std::min(readingTop, mark.y0);
                        }
                        frame.marks.push_back(std::move(mark));
                    }
                }
            }
        }

        // Each word underlined; with boundaries on, the underlines stop short
        // of each other, and the gaps are where the words divide.
        const bool underline = layers.boundaries || layers.familiarity;
        const float inset = layers.boundaries ? std::max(1.0f, glyph * 0.06f) : 0.0f;
        // Clear of the glyphs' lowest strokes, which the measured band leaves
        // out, but never more than a third of the way to the next line.
        const float underGap = std::max(1.0f, std::min(glyph * metrics.underGap, room.after / 3.0f));
        const float underTop = g1 + underGap;
        if (underline)
        {
            std::size_t index = 0;
            for (const WordMark &word : ann.words)
            {
                if (word.entryId == 0 || word.endCp <= word.beginCp)
                {
                    continue; // punctuation, symbols, Latin: no word to mark
                }
                const auto [a, b] = runOf(word.beginCp, word.endCp);
                DrawnMark mark;
                mark.kind = MarkKind::Underline;
                mark.tone = layers.familiarity ? toneOf(word.known) : (index % 2 == 0 ? Tone::Plain : Tone::Plain2);
                if (line->vertical)
                {
                    mark.x1 = g0 - 1.0f;
                    mark.x0 = mark.x1 - metrics.underline;
                    mark.y0 = a + inset;
                    mark.y1 = std::max(mark.y0 + 1.0f, b - inset);
                }
                else
                {
                    mark.x0 = a + inset;
                    mark.x1 = std::max(mark.x0 + 1.0f, b - inset);
                    mark.y0 = underTop;
                    mark.y1 = underTop + metrics.underline;
                }
                frame.marks.push_back(std::move(mark));
                ++index;
            }
        }

        // Grammar: a bracket under each pattern, named where there is room,
        // and the part of speech of the word under the pointer (rows only).
        if (layers.grammar && !line->vertical)
        {
            const float bracketTop = underTop + (underline ? metrics.underline + 2.0f : 0.0f);
            const float bracketHeight = std::max(3.0f, glyph * 0.12f);
            const float labelPx = std::max(metrics.minLabel / metrics.pixelsPerUnit, glyph * metrics.labelScale);
            for (const PatternMark &pattern : ann.patterns)
            {
                if (pattern.endCp <= pattern.beginCp)
                {
                    continue;
                }
                const auto [a, b] = runOf(pattern.beginCp, pattern.endCp);
                DrawnMark bracket;
                bracket.kind = MarkKind::Bracket;
                bracket.tone = Tone::Grammar;
                bracket.x0 = a;
                bracket.x1 = b;
                bracket.y0 = bracketTop;
                bracket.y1 = bracketTop + bracketHeight;
                const float labelBottom = bracket.y1 + 1.0f + labelPx * 1.2f;
                frame.marks.push_back(bracket);
                if (!pattern.name.empty() && labelBottom - g1 <= room.after)
                {
                    DrawnMark label;
                    label.kind = MarkKind::Label;
                    label.tone = Tone::Grammar;
                    label.size = labelPx;
                    label.text = pattern.name;
                    label.x0 = a;
                    label.x1 = b;
                    label.y0 = bracket.y1 + 1.0f;
                    label.y1 = labelBottom;
                    frame.marks.push_back(std::move(label));
                }
            }
            if (hoveredLine == line->id)
            {
                for (const WordMark &word : ann.words)
                {
                    if (hoveredCp < word.beginCp || hoveredCp >= word.endCp || word.partOfSpeech.empty())
                    {
                        continue;
                    }
                    const auto [a, b] = runOf(word.beginCp, word.endCp);
                    DrawnMark label;
                    label.kind = MarkKind::Label;
                    label.tone = Tone::Grammar;
                    label.size = labelPx;
                    label.text = word.partOfSpeech;
                    label.x0 = a;
                    label.x1 = b;
                    label.y1 = readingTop - 1.0f;
                    label.y0 = label.y1 - labelPx * 1.2f;
                    frame.marks.push_back(std::move(label));
                    break;
                }
            }
        }
    }
    return frame;
}

} // namespace Kaiwa::ScreenText
