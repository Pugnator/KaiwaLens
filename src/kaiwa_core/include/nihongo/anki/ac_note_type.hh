/**
 * @file ac_note_type.hh
 * @brief KaiwaLens's own Anki note type, and the text that goes into it.
 *
 * Save used to land in Anki's stock Basic: Arial on white, no language set
 * (so kanji could take Chinese glyph forms), the reading as plain text and
 * one gloss. The note type here carries its own fields, templates and
 * styling ("Paper", picked by the owner on 2026-10-07): the word large in a
 * Mincho face, furigana over it on the answer, every sense, an example
 * sentence with the word marked, and the level and word class.
 *
 * Fields are HTML in Anki; everything the dictionary says is text, so it is
 * escaped here before it becomes a field.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace Anki
{

/// The note type's name in Anki; Save creates it when it is missing.
inline constexpr const char *kNoteTypeName = "KaiwaLens Vocab";

/// One card of a note type.
struct CardTemplate
{
    std::string name;
    std::string front;
    std::string back;
};

/// Everything AnkiConnect's createModel takes.
struct NoteTypeSpec
{
    std::string name;
    std::vector<std::string> fields; ///< In order; the first is the sort field.
    std::string css;
    std::vector<CardTemplate> templates;
};

/// The KaiwaLens note type: Expression, Reading, Furigana, Meaning,
/// SentenceJa, SentenceEn, Level, PartOfSpeech; one recognition card.
KAIWA_API NoteTypeSpec kaiwaNoteType();

/// & < > " ' as entities: dictionary text as an Anki field.
KAIWA_API std::string escapeHtml(std::string_view text);

/**
 * @brief Anki's furigana syntax for a word: 降[ふ]る, お 茶[ちゃ].
 *
 * Built on distributeFurigana, so a run of kanji takes one reading
 * (天気予報[てんきよほう]); a space goes before every bracketed run that
 * follows other text, which is where Anki's {{furigana:}} filter starts a
 * run. Empty when @p reading is empty or the word needs no reading.
 */
KAIWA_API std::string bracketFurigana(std::string_view surface, std::string_view reading);

/**
 * @brief The Meaning field: one sense as plain text, several as a list.
 *
 * Each sense is its glosses joined by "; ". Senses with no gloss are
 * dropped; empty when none is left.
 */
KAIWA_API std::string meaningsHtml(const std::vector<std::vector<std::string>> &senses);

/**
 * @brief An example sentence, escaped, with the word marked.
 *
 * The first of @p forms found in @p sentence is wrapped in
 * `<span class="kl-mark">`; the dictionary form and the form as scanned
 * are both worth trying, since examples conjugate. Unmarked when none
 * occurs.
 */
KAIWA_API std::string markedSentence(std::string_view sentence, const std::vector<std::string> &forms);

/// Text for an Anki search term: `\`, `"`, `*`, `_` escaped, so a word is
/// matched as written rather than as a wildcard.
KAIWA_API std::string escapeSearch(std::string_view text);

/// "N4" for JLPT level 4 (5 = N5 ... 1 = N1); empty for 0 or out of range.
KAIWA_API std::string jlptLabel(uint32_t level);

} // namespace Anki
