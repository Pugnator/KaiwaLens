/**
 * @file reading_strip.hh
 * @brief Everything the reading strip DECIDES, away from the window
 *        (spec 022, US1).
 *
 * Watch mode already notices a subtitle change, reads it, and shows the result
 * without taking focus. This turns that result into one line: the sentence
 * word by word, a reading above each word, each word coloured by how well the
 * learner knows it.
 *
 * The split is the same one popup_text, popup_interaction, word_card_model and
 * furigana_layout already use in this application, and for a harder reason
 * here: the interface tests (kaiwa_ui_tests) drive the window, but only a
 * few paths through it. Every statement the spec makes about the strip is
 * therefore a statement about a function in this file - where it goes, whether
 * it wraps, what colour a word is, what the log records - and the window is
 * reduced to measuring text and drawing.
 */
#pragma once

#include "familiarity.hh"
#include "translation_source.hh"

#include "nihongo/furigana.hh"
#include <optional>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace KaiwaUI::Strip
{

struct Rect
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

/// Which side of the watched region the strip took.
enum class Side
{
    Below,
    Above
};

struct Placement
{
    Rect rect;
    Side side = Side::Below;
    int32_t rowCount = 1;
};

/**
 * @brief Where the strip goes.
 *
 * Below the watched region when it fits, above it when it does not, never
 * overlapping it, always inside the screen, and never taller than
 * `maxHeightFraction` of the screen (the spec's "no more than the bottom
 * fifth" for a whole-screen region).
 *
 * Total: degenerate inputs - a zero-sized screen, a region larger than the
 * screen - clamp rather than assert. A subtitle at an odd moment must not be
 * able to take the app down.
 */
Placement placeStrip(const Rect &region, const Rect &screen, const Rect &desired, float maxHeightFraction = 0.20f);

/// One rendered row: a half-open range over the token list, and its width.
struct Row
{
    std::size_t firstToken = 0;
    std::size_t endToken = 0; ///< exclusive
    float width = 0.0f;
};

/**
 * @brief Wrap tokens into at most `maxRows` rows within `maxWidth`.
 *
 * Never shrinks anything: this returns rows, not a scale. A line too long for
 * `maxRows` keeps its size and the overflow is left out of the rows, because a
 * subtitle rendered below the readable floor helps nobody (spec US1 scenario
 * 5). A single token wider than `maxWidth` still gets its own row - dropping
 * it would hide a word.
 */
std::vector<Row> wrapTokens(const std::vector<float> &tokenWidths, float maxWidth, int32_t maxRows = 2);

/// One word on the strip. See data-model.md.
struct Token
{
    std::string surface;
    std::string reading; ///< Empty when the word needs none, or is unknown.
    std::string dictionaryForm;
    std::string inflection;
    uint32_t entryId = 0; ///< 0 = the dictionary does not know it.
    Familiarity familiarity = Familiarity::New;
    int32_t distinctDays = 0; ///< The count behind `familiarity` (FR-012).
    std::size_t beginCp = 0;
    std::size_t endCp = 0;
    /// Prepared on the worker; absent for tour/test lines using normal kana ruby.
    std::optional<std::vector<Nihongo::FuriganaSegment>> annotations;
    std::string meaning;                      ///< Full first dictionary gloss for the hover preview.
    std::optional<std::string> inlineMeaning; ///< Compact sense; empty for contextual grammar.
    bool dim = false;                         ///< Not final yet (Hear's unfinished text): drawn fainter.
};

/// The whole strip for one recognised line.
struct Line
{
    std::string text; ///< As recognised, verbatim.
    std::vector<Token> tokens;
    TranslationLine translation;
    /// True when the line was recognised but nothing in it is a known word:
    /// the strip shows the raw text and says so, rather than rendering blank.
    bool noWordsRecognised = false;
    /// How big the words are where they were read: the typical glyph size of
    /// the recognised lines, in screen pixels (spec 036). 0 when nothing was
    /// measured - a line from the clipboard - and the strip keeps its own size.
    float glyphSize = 0.0f;
    /// True while the line's words are still being looked up, off the UI
    /// thread (watch_window.cc, 2026-10-06): the strip shows the text as
    /// read and its translation row, not "no words" - that is not known yet.
    bool wordsPending = false;
    /// When above 0, the words are drawn at exactly this font size in pixels,
    /// whatever else is measured (Hear, spec 066: the learner chose the size).
    /// glyphSize is then ignored.
    float fontSize = 0.0f;
    /// False for a line with nothing to translate beneath it (Hear): no
    /// legend, no translation row, no note.
    bool showTranslation = true;
    /// Most rows the words may take; the strip's own is two. Hear sets as many
    /// as its rectangle holds (spec 066).
    int32_t maxRows = 2;
};

/**
 * @brief The font size the strip draws its words at (spec 036): the size at
 * which its own glyphs are @p glyphSize tall, given the font's ink per unit
 * of size @p inkPerSize (measured from the font). Held between half and
 * three times @p fallback, the size the strip has without a measure, which
 * it also returns when @p glyphSize or @p inkPerSize is not positive.
 */
float wordSize(float glyphSize, float inkPerSize, float fallback);

/// Distinct days looked up, for one surface. Injected so this file queries
/// nothing - the caller owns Notes::LookupLog.
using DistinctDaysFn = std::function<int32_t(const std::string &)>;

/// Whether the learner has saved this word to their flashcards. Injected for
/// the same reason.
using SavedFn = std::function<bool(const std::string &)>;

/**
 * @brief Build the strip's model once per OCR result.
 *
 * Built on the result path rather than per frame: measured, tokenizing a
 * subtitle-length line is below the noise floor of a process-level timer, but
 * doing dictionary work every frame would put it there (research R7).
 *
 * A `tokens` list that is empty is not an error - it is the menu, the logo,
 * the line of Latin text - and yields a Line carrying the raw text with
 * `noWordsRecognised` set.
 */
Line buildLine(const std::string &recognisedText, std::vector<Token> tokens, const FamiliarityRule &rule,
               const DistinctDaysFn &distinctDaysOf, const SavedFn &savedOf, const TranslationLine &translation);

/**
 * @brief The FR-012 log line: the inputs, not only the outcome.
 *
 * Carries the recognised text, every token with its reading, and for each
 * token BOTH its state and the count that produced it - because "that word
 * should not be blue" is either a wrong rule or a wrong count, and the log
 * has to separate them (constitution II).
 */
std::string renderLogLine(const Line &line, const Placement &placement);

} // namespace KaiwaUI::Strip
