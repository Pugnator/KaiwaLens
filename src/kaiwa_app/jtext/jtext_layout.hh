/**
 * @file jtext_layout.hh
 * @brief Japanese text as words, laid out in either writing direction, with
 *        no renderer in sight (spec 025, contracts/jtext-widget.md).
 *
 * The caller hands over WORDS - each with its text, its colour role, an
 * optional reading and whether the learner can act on it - and gets back
 * where every glyph and every word sits. Horizontal: rows left to right,
 * wrapping between words. Vertical: columns top to bottom, right to left,
 * with the vertical form of each glyph applied (vertical_forms.hpp).
 *
 * Kept apart from ImGui the way furigana_layout was (#289, section 3): the caller
 * supplies a measuring function, so cpp_tests exercise the arithmetic with a
 * stub and the widget passes the live font.
 */
#pragma once

#include "nihongo/furigana.hh"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace JText
{

/// A point or a size in the widget's own pixels.
struct Vec2
{
    float x = 0.0f;
    float y = 0.0f;
};

enum class Direction
{
    Horizontal,
    Vertical
};

/// A theme colour by ROLE. Callers name roles, never colours; the widget
/// resolves them against kaiwaTheme() when it draws.
enum class ColourRole
{
    Ink,
    InkSoft,
    WordNew,
    WordLearning,
    WordKnown,
    ExampleWord0,
    ExampleWord1,
    ExampleWord2,
    ExampleWord3,
    ExampleWord4,
    PopupWord0, ///< The capture popups' five hues, on the popup ground.
    PopupWord1,
    PopupWord2,
    PopupWord3,
    PopupWord4,
    Accent
};

/// One word as the caller means it. Carries no character positions.
/// A line under one word, apart from a span's: solid or dotted, so two
/// kinds of word differ by more than colour (spec 032 T060).
enum class WordMark
{
    None,
    Solid,
    Dotted
};

struct Token
{
    std::string text; ///< As written on the source.
    ColourRole role = ColourRole::Ink;
    std::string ruby; ///< Reading to place over (beside) the word; empty for none.
    /// Ruby already aligned to the word by the caller (the strip aligns an
    /// inflected form against its dictionary form; the card its reading
    /// lines) - used instead of `ruby` when not empty. The alignment is
    /// decided in core either way; the layout only places it.
    std::vector<Nihongo::FuriganaSegment> rubySegments;
    int32_t span = -1;       ///< Underline span the word belongs to; contiguous words sharing it share one line.
    bool actionable = false; ///< A dictionary word the learner can hover, click, pin and step to.
    bool pinned = false;     ///< Drawn with the pinned mark; the caller keeps the state.
    bool dim = false;        ///< Drawn fainter, with its reading: text that is not final yet (Hear).
    WordMark mark = WordMark::None;
};

/// How a glyph is drawn in a column (Cell::form).
enum class VerticalForm
{
    None,       ///< Upright, as in a row.
    Substitute, ///< The font's own vertical glyph (its `vert` feature).
    Rotate      ///< Turned a quarter turn clockwise, on the em box's centre line.
};

/// How one character stands in a column, as the font and Unicode say
/// (vertical_font.hh answers it for a real font).
struct VerticalGlyph
{
    uint32_t draw = 0;        ///< The code point to draw: an alias for the font's vertical glyph, or the character.
    bool rotate = false;      ///< Turned; advances by its horizontal width.
    bool substituted = false; ///< `draw` is one of the font's own alternates (vertical, or Japanese).
    float advance = 1.0f;     ///< Down the column, in em: vmtx upright, the glyph's width turned (<= 0: measure it).
    float topBearing = -1.0f; ///< From the cell's top to the glyph's top, in em; < 0 unknown.
};

/// The measuring the layout needs, injected so it runs without a font.
struct Measure
{
    /// Advance of a UTF-8 run at a glyph size, in pixels.
    std::function<float(std::string_view utf8, float size)> width;
    /// Height of a line at glyph size 1.0 (scaled by the layout); 1.0 for a
    /// font whose line height equals its size.
    float lineHeight = 1.0f;
    /// A full-width glyph's advance at size 1.0: the em as a fraction of the
    /// size. Not 1 for ImGui, which sizes a font by its whole line - ascent
    /// to descent, 1.448 em for the bundled font - so a column, one em wide,
    /// is narrower than the size.
    float em = 1.0f;
    /// How a character stands in a column. Unset: every glyph upright,
    /// advancing by its own width, placed by the line - what a font without
    /// vertical tables gets.
    std::function<VerticalGlyph(uint32_t codepoint)> vertical;
};

struct Request
{
    std::vector<Token> tokens;
    Direction direction = Direction::Horizontal;
    /// One of the two: a glyph size, or a box to fit (the largest size at
    /// which the words fit, in 0.5 px steps).
    float fontSize = 0.0f;
    Vec2 fit{};
    /// Maximum extent along the writing direction before breaking (width
    /// for horizontal, height for vertical); 0 = never break.
    float wrap = 0.0f;
    float rubyScale = 0.5f; ///< [H] the card headline's value
    float lineGap = 1.0f;   ///< [H] between ruby and base, and between lines
    float wordGap = 0.0f;   ///< [H] between words along the writing direction
};

/// One glyph as drawn: which token, which codepoint AFTER the vertical form
/// applied, where, how big, and whether it is turned a quarter turn.
struct Cell
{
    int32_t token = 0;
    uint32_t codepoint = 0;
    int32_t byteBegin = 0; ///< The glyph's bytes within its token's text.
    int32_t byteEnd = 0;
    Vec2 pos{};
    Vec2 size{};
    bool rotate = false;
    VerticalForm form = VerticalForm::None;
    int32_t line = 0; ///< Row (horizontal) or column (vertical) index, in reading order.
    /// Upright in a column: the glyph's top this far below the cell's top,
    /// in pixels (the font's vmtx top bearing); < 0 when the font has none.
    float inkTop = -1.0f;
};

/// A word's rectangle on one line; a word broken across lines has two.
struct WordRect
{
    int32_t token = 0;
    Vec2 min{};
    Vec2 max{};
    int32_t line = 0;
};

/// A word's ruby, placed: one position per segment, above (horizontal) or
/// to the right (vertical) of its base run.
struct RubyRun
{
    int32_t token = 0;
    std::vector<Nihongo::FuriganaSegment> segments;
    std::vector<Vec2> positions;
};

struct Layout
{
    Direction direction = Direction::Horizontal;
    float fontSize = 0.0f;
    float rubyScale = 0.5f;
    std::vector<Cell> cells;
    std::vector<WordRect> words;
    std::vector<RubyRun> ruby;
    Vec2 size{};
    int32_t lines = 0;
};

/// The layout for @p request under @p measure. Deterministic; cells in
/// reading order; every glyph of every token exactly once; a word breaks
/// inside itself only when it alone is longer than the wrap.
Layout layout(const Request &request, const Measure &measure);

/// Codepoints of a UTF-8 string, in order. Shared with the widget's tests.
std::vector<uint32_t> codepoints(std::string_view utf8);

} // namespace JText
