/**
 * @file translation_worker.hpp
 * @brief Finding the strip's translation, off the UI thread (spec 022, US4).
 *
 * Two sources, in the order translation_source.cc ranks them: the example
 * sentences, by exact match (a full scan of about 25 ms), and - only if the
 * learner configured one - an external translator over the network. Neither
 * belongs in a frame, so one worker thread does both for the newest line and
 * drops a line a newer one replaced before it started.
 *
 * The translator speaks the LibreTranslate protocol - POST {"q", "source",
 * "target", "format"}, answer {"translatedText"} - which LibreTranslate
 * itself and several self-hosted services accept. It is contacted only when
 * Settings has an address for it (FR-009): no address, no request, whatever
 * else is set.
 */
#pragma once

#include "translation_source.hpp"

#include <optional>
#include <string>

namespace KaiwaUI::Translation
{

/// The translator in Settings. Empty endpoint: none configured.
struct Translator
{
    std::string name; ///< As the strip names it; the address when unnamed.
    std::string endpoint;
};

/// From strip.translator.name / strip.translator.endpoint.
Translator configuredTranslator();

/// What a translator said.
struct Reply
{
    bool reached = false; ///< false: no answer at all (refused, timed out)
    std::string text;     ///< the translation, "" when there is none
    std::string error;    ///< its own error, when it answered with one
};

/// The request body for @p text, Japanese to English.
std::string requestBody(const std::string &text);

/// Reads an answer: HTTP @p status and its @p body.
Reply parseReply(long status, const std::string &body);

/// One request to @p translator, blocking up to @p timeoutMs. Never called
/// with an empty endpoint.
Reply translate(const Translator &translator, const std::string &text, int timeoutMs = 8000);

/// The recognised text as the corpus would store it: without the spaces
/// and line breaks OCR puts between boxes, which a sentence does not have.
std::string asSentence(const std::string &recognised);

/// Look for @p recognised's translation. Replaces a request not yet started.
void request(const std::string &recognised);

/// A finished lookup: the text it was for, and what may be shown.
struct Result
{
    std::string recognised;
    TranslationLine line;
};

/// The newest finished lookup, once.
std::optional<Result> takeResult();

} // namespace KaiwaUI::Translation
