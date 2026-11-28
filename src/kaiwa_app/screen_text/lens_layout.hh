/// @file lens_layout.hh
/// @brief Lens Mode (spec 068): where each mark goes over the screen's text,
/// with no window and no font (research R6). The lens host draws what this
/// places; tests prove the placement on synthetic lines.
#pragma once

#include "screen_text/text_cache.hh"

#include <cstddef>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

namespace Kaiwa::ScreenText
{

/// A reading over a run of kanji, in code points of the line's text.
struct RubyRun
{
    std::size_t beginCp = 0;
    std::size_t endCp = 0; ///< exclusive
    std::string reading;
};

/// How well the learner knows a word, as the strip's rule says (spec 022).
enum class WordKnown : uint8_t
{
    New,
    Learning,
    Known
};

/// One word of a line, as the engine divides it (data-model WordMark).
struct WordMark
{
    std::size_t beginCp = 0;
    std::size_t endCp = 0; ///< exclusive
    uint32_t entryId = 0;  ///< 0: the dictionary does not know it
    std::vector<RubyRun> ruby;
    WordKnown known = WordKnown::New;
    std::string partOfSpeech; ///< the class label the card shows, empty when unknown
};

/// A grammar pattern the catalogue found across a line.
struct PatternMark
{
    std::size_t beginCp = 0;
    std::size_t endCp = 0; ///< exclusive
    std::string id;
    std::string name;
};

/// What the engine says of one current line (data-model AnnotatedLine).
struct AnnotatedLine
{
    uint64_t lineId = 0;
    std::string text; ///< the line's text when it was annotated: a replaced line with another text is not this one
    std::vector<WordMark> words;
    std::vector<PatternMark> patterns;
};

/// The learner's choice of what the lens draws (FR-014).
struct LayerChoice
{
    bool furigana = true;
    bool boundaries = true;
    bool familiarity = true;
    bool grammar = false; ///< [H]
    bool hideKnownReadings = false;
    bool operator==(const LayerChoice &) const = default;
};

enum class MarkKind : uint8_t
{
    Reading,   ///< text: a word's reading over its kanji
    Underline, ///< a word's underline; the gaps between them are the boundaries
    Bracket,   ///< a grammar pattern's extent, under the line
    Label,     ///< text: a pattern's name, or the hovered word's part of speech
};

/// What the underline of a word says, for its colour.
enum class Tone : uint8_t
{
    Plain,  ///< boundaries only: alternate words
    Plain2, ///< boundaries only: the other alternate
    New,    ///< familiarity
    Learning,
    Known,
    Grammar,
};

/// One mark, in desktop units. Text marks carry their size in pixels and are
/// centred on their rectangle (a reading may be wider than its kanji).
struct DrawnMark
{
    MarkKind kind = MarkKind::Underline;
    float x0 = 0.0f;
    float y0 = 0.0f;
    float x1 = 0.0f;
    float y1 = 0.0f;
    float size = 0.0f; ///< text pixel size, for Reading and Label
    std::string text;
    Tone tone = Tone::Plain;
    bool vertical = false; ///< a reading beside a column, written top to bottom
};

/// The whole lens for one monitor (data-model LensFrame).
struct LensFrame
{
    Rect monitor;
    std::vector<DrawnMark> marks;
    bool empty() const
    {
        return marks.empty();
    }
};

/// The sizes the layout uses, measured against the glyph size (036) [H].
struct LensMetrics
{
    float readingScale = 0.5f;  ///< a reading's size as a share of its line's glyphs
    float minReading = 9.0f;    ///< pixels; below this a reading is unreadable: the line's readings are left out
    float underline = 2.0f;     ///< thickness, desktop units
    float underGap = 0.12f;     ///< space between the glyphs and their underline, as a share of the glyphs
    float overGap = 0.16f;      ///< space between the glyphs and their readings: the measured band sat up to
                                ///< 15 % of the glyphs inside their top strokes; with it no reading
                                ///< touches the ink at 100 % or 150 % (decision log 019)
    float labelScale = 0.36f;   ///< a pattern name's size as a share of the glyphs
    float minLabel = 9.0f;      ///< pixels
    float pixelsPerUnit = 1.0f; ///< screen pixels per desktop unit: 2 on a Retina Mac, 1 elsewhere
};

/// Where character @p cp of @p line begins and ends along the line, in
/// desktop units (x for a row, y for a column), from its spans; an even split
/// where the line has none (R8's fallback).
std::pair<float, float> charExtent(const CacheLine &line, std::size_t cp);

/// The glyphs' band across the line: top and bottom for a row, left and
/// right for a column. The detector pads the box; the glyph size is the ink
/// (036), centred in it.
std::pair<float, float> glyphBand(const CacheLine &line);

/// Places every mark the layers ask for over @p lines (current lines only),
/// from their annotations. A line with no annotation yet gets no mark. @p
/// hoveredLine and @p hoveredCp name the word under the pointer, whose part
/// of speech the grammar layer labels (0 / npos: none).
LensFrame layoutLens(const Rect &monitor, const std::vector<const CacheLine *> &lines,
                     const std::unordered_map<uint64_t, AnnotatedLine> &annotations, const LayerChoice &layers,
                     uint64_t hoveredLine = 0, std::size_t hoveredCp = static_cast<std::size_t>(-1),
                     const LensMetrics &metrics = {});

/// The number of code points in UTF-8 @p text.
std::size_t codePointCount(const std::string &text);

} // namespace Kaiwa::ScreenText
