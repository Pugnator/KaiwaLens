/**
 * @file translation_source.hpp
 * @brief What the translation line is allowed to claim (spec 022, US4).
 *
 * KaiwaLens has no machine translation. What it has is the example-sentence
 * corpus - measured 2026-09-05: 248,888 Japanese sentences, 232,907 with an
 * English link - and that lookup is an EXACT sentence match. Generous for a
 * sentence that is in Tatoeba, irrelevant for an arbitrary subtitle, so "no
 * translation available" is the expected everyday answer for real video and
 * the design says so rather than hiding it.
 *
 * Hence this module, which exists to enforce one invariant: text is never
 * shown without a named source. Constitution V - data truth belongs to the
 * source - has no exception for "close enough", and a near-miss sentence
 * presented as the meaning is a confident lie the learner cannot detect.
 */
#pragma once

#include <ctime>
#include <string>

namespace KaiwaUI
{

enum class TranslationSourceKind
{
    None,    ///< Nothing trustworthy. The line says so and offers a fix.
    Corpus,  ///< The example-sentence corpus, by exact sentence match.
    External ///< A translator the learner configured, named on screen.
};

struct TranslationLine
{
    TranslationSourceKind source = TranslationSourceKind::None;
    /// Shown beside the text. Empty ONLY when `text` is empty - that pairing
    /// is the whole point of this file.
    std::string sourceName;
    std::string text;
    std::time_t at = 0;
    /// Set when a CONFIGURED translator could not be reached. The line says
    /// this instead of quietly falling back to another source.
    std::string failure;
};

/**
 * @brief Decide what may be shown.
 *
 * @param corpusText      The linked English sentence, "" when the sentence is
 *                        not in the corpus.
 * @param translatorName  "" unless the learner configured a translator. When
 *                        empty, `translatorText` is ignored entirely: an
 *                        unconfigured translator is never contacted, so it can
 *                        never have produced anything (FR-009).
 * @param translatorText  What that translator returned, "" on failure.
 * @param translatorError Why it failed, "" when it did not.
 *
 * The corpus wins when both are available: a built-in, offline, exact match
 * beats a network round trip.
 */
TranslationLine buildTranslationLine(const std::string &corpusText, const std::string &translatorName,
                                     const std::string &translatorText, const std::string &translatorError,
                                     std::time_t now);

/// What the screen says when there is nothing: the fact, then what the reader
/// can do about it (constitution IV).
std::string noTranslationMessage();

/// One line for the log and for a hover: which source, and when.
std::string describeTranslation(const TranslationLine &line);

} // namespace KaiwaUI
