/**
 * @file furigana.hh
 * @brief Align a word with its reading to produce per-group ruby (issue #289).
 *
 * A word card that prints 食べる and たべる side by side has told the reader
 * that the two are related and nothing more. What a learner needs is which
 * part of the reading belongs to the kanji: 食[た]べる. That mapping is not in
 * the dictionary — JMdict stores the surface and the reading as whole strings
 * — so it has to be recovered by alignment.
 *
 * The kana in the surface are the anchors. Everything between two anchors
 * belongs to the kanji run between them, and a run of adjacent kanji is one
 * group: 日本語/にほんご yields a single 日本語[にほんご] rather than a guess
 * at which mora belongs to which character. Guessing per-character would be
 * wrong often enough to mislead, and being silent about it is honest.
 */

#pragma once

#include "kaiwa_api.hh"

#include <string>
#include <string_view>
#include <vector>

namespace Nihongo
{

/**
 * @brief One run of surface text with the reading that belongs to it.
 */
struct FuriganaSegment
{
    std::string text;     ///< Surface run, as written.
    std::string furigana; ///< Reading for @ref text; empty when it needs none.

    bool operator==(const FuriganaSegment &) const = default;
};

/**
 * @brief Split @p surface into ruby segments against @p reading.
 *
 * Kana in the surface anchor the alignment; the text between anchors is
 * assigned to the kanji run that separates them.
 *
 * Alignment can fail — an irregular reading (今日/きょう is fine, but 大人/
 * おとな has no per-character correspondence at all), a reading that simply
 * does not match the surface, or a surface whose kana appear in a different
 * order than the reading. On failure this returns a single segment holding the
 * whole surface and the whole reading, which is exactly the flat display we
 * have today. Degrading to "no worse than before" is deliberate: a wrong ruby
 * placement teaches a learner something false, while a whole-word reading only
 * fails to teach them something extra.
 *
 * @param surface Word as written (may be kanji, kana, or mixed).
 * @param reading Kana reading of the whole word.
 * @return Segments in surface order. Empty only when @p surface is empty.
 */
KAIWA_API std::vector<FuriganaSegment> distributeFurigana(std::string_view surface, std::string_view reading);

/**
 * @brief As @ref distributeFurigana, for an inflected surface.
 *
 * The dictionary gives a reading for the dictionary form, but the text on
 * screen is conjugated: 食べる/たべる against the surface 食べました. The
 * shared stem is measured from the end — the inflected tail is what differs —
 * and the tail is emitted as a segment needing no ruby, since it is kana the
 * reader can already read.
 *
 * @param inflectedSurface The conjugated form as written (食べました).
 * @param dictionarySurface The dictionary form (食べる).
 * @param dictionaryReading Reading of the dictionary form (たべる).
 */
KAIWA_API std::vector<FuriganaSegment> distributeFuriganaInflected(std::string_view inflectedSurface,
                                                                   std::string_view dictionarySurface,
                                                                   std::string_view dictionaryReading);

/**
 * @brief Pick the right alignment for a word card and return its segments.
 *
 * The card is opened by hovering a word in scanned text, so the form on screen
 * is usually conjugated while the entry behind it is not. Aligning against the
 * dictionary form would answer 認めました with 認[みと]める — correct about the
 * entry, but not about anything the reader can see. Aligning against
 * @p scannedSurface puts the reading over the characters actually in front of
 * them and leaves the inflected tail bare, since it is kana they can read.
 *
 * This is the rule, in one place, so the display layer only has to draw:
 *   - no scanned surface (the entry was reached some other way, e.g. a
 *     dictionary search), or it is the dictionary form already -> plain
 *     alignment against @p dictionarySurface;
 *   - otherwise -> inflected alignment against @p scannedSurface.
 *
 * Both paths degrade to a single whole-word segment when alignment cannot be
 * trusted, so a caller can always render the result.
 *
 * @param scannedSurface Form as it appeared on screen; may be empty.
 * @param dictionarySurface Dictionary spelling the entry was found under.
 * @param dictionaryReading Reading of @p dictionarySurface.
 */
KAIWA_API std::vector<FuriganaSegment> distributeFuriganaForDisplay(std::string_view scannedSurface,
                                                                    std::string_view dictionarySurface,
                                                                    std::string_view dictionaryReading);

/// Align surface readings, then ask Lua for Off/Kana/Romaji/Kiriji annotations.
/// Call on a worker: it enters the shared Lua state.
KAIWA_API std::vector<FuriganaSegment> readingAnnotations(const std::string &surface, const std::string &dictionaryForm,
                                                          const std::string &reading, const std::string &mode,
                                                          const std::string &coverage = "");

/// Lua policy for contextual, concise Watch meaning helpers (spec 058).
KAIWA_API std::string watchGrammarMask(const std::string &text);
KAIWA_API std::string watchInlineMeaning(const std::string &mask, std::size_t first, std::size_t last,
                                         const std::string &gloss);

} // namespace Nihongo
