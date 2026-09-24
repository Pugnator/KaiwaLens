/**
 * @file word_card_model.hpp
 * @brief What the redesigned word card shows, computed away from ImGui (#338).
 *
 * The card's header draws the scanned word large, with the grammar traced on
 * the word itself: an over-bracket on the stem (the part that survives
 * deinflection) and an under-bracket labelled with the construction the tail
 * is (ません → "polite negative"). Next to it, the reading of the form
 * actually on screen — たべません, not たべる.
 *
 * All of that is string geometry and span arithmetic, so it lives here and
 * is unit-tested without a window (tst_word_card_model.cc); the window only
 * measures pixels and draws lines. Same split as popup_text and
 * furigana_layout, for the same reason.
 */

#pragma once

#include "nihongo/grammar/constructions.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace KaiwaUI
{

/// A span over the scanned surface, in CODEPOINTS (tokenizer convention),
/// with the label the bracket carries.
struct CardSpan
{
    std::size_t from = 0; ///< inclusive
    std::size_t to = 0;   ///< exclusive
    std::string label;

    /// What the label is short for, for the hover explanation: the
    /// construction's full name (～なければならない (obligation)) and its
    /// learner-facing meaning (must do; have to do). "obligation" under a
    /// bracket is a label, not an explanation, and the catalogue already
    /// holds the explanation (field report, 2026-09-13). Both empty for
    /// brackets with nothing more to say than their label.
    std::string fullName;
    std::string meaning;

    bool operator==(const CardSpan &) const = default;
};

/// Everything the card header needs, precomputed.
struct WordCardModel
{
    /// The scanned surface, as hovered — the dominant element.
    std::string surface;

    /// Reading of the INFLECTED form (たべません), built by mapping the
    /// dictionary reading onto the scanned surface. Empty when alignment
    /// declined; the card then shows the dictionary reading instead of a
    /// wrong guess.
    std::string inflectedReading;

    /// Over-bracket: the stem — the prefix shared with the dictionary form.
    /// Empty (from == to) when the word is uninflected or nothing is shared.
    CardSpan stem;

    /// Under-brackets: recognized constructions inside the surface, labelled.
    std::vector<CardSpan> constructions;

    /// Dictionary form and its first gloss, for the compact line under the
    /// header (食べる / to eat).
    std::string dictionaryForm;
    std::string gloss;
    /// Kana reading of the DICTIONARY form — the line pitch accent renders
    /// on (#341): accent is a property of the lexeme, and drawing a contour
    /// over a conjugated form would assert something the data does not say.
    std::string dictionaryReading;
};

/**
 * @brief Build the header model for one scanned word.
 *
 * @param scannedSurface The hovered text, as scanned.
 * @param dictionaryForm Dictionary form of the top-ranked entry ("" allowed).
 * @param dictionaryReading Kana reading of the dictionary form.
 * @param gloss First meaning of the top-ranked entry.
 * @param matches Construction matches for @p scannedSurface (codepoint
 *        offsets, as ConstructionFinder returns them). Out-of-range spans
 *        are clipped; empty ones dropped.
 * @param inflectionLabel What the inflected tail IS ("polite negative"),
 *        from WordAnalyzer's ConjugationInfo. Plain inflections like ません
 *        are not in the construction catalogue — they belong to the
 *        deinflection engine — so when no construction covers the tail and
 *        the word is inflected, this label gets the under-bracket instead.
 */
WordCardModel buildWordCardModel(const std::string &scannedSurface, const std::string &dictionaryForm,
                                 const std::string &dictionaryReading, const std::string &gloss,
                                 const std::vector<Grammar::ConstructionMatch> &matches,
                                 const std::string &inflectionLabel = {});

/// The kanji the card's Kanji tab lists, in order, each once: those of
/// what was looked up; for a word looked up in kana, those of
/// @p shownSpelling - the one spelling the card shows under it - and no
/// other. Not every spelling of every entry: おはぎ listed 御 from 御萩,
/// a spelling the card never shows (field report, 2026-09-24).
std::vector<uint32_t> cardKanji(const std::string &lookedUp, const std::string &shownSpelling);

/// Codepoint count of a UTF-8 string — the unit every span here uses.
std::size_t cardCodepointCount(const std::string &utf8);

/// The UTF-8 prefix covering the first @p codepoints codepoints, for
/// measuring bracket x-positions with the renderer's own text metrics.
std::string cardUtf8Prefix(const std::string &utf8, std::size_t codepoints);

} // namespace KaiwaUI
