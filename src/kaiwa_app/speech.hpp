/**
 * @file speech.hpp
 * @brief Saying a Japanese word out loud (spec 022, US5).
 *
 * The audio dictionary is not what its name suggests. Measured 2026-09-05 on
 * the installed corpus: `TatoebaAudio` holds 6,332 rows of METADATA - sentence
 * id, author, licence - and no audio at all; the recordings live behind
 * https://tatoeba.org/en/audio/download/<id> and would be fetched per play.
 * That is 6,332 of 248,888 sentences, about 2.5%, and they are sentences, not
 * words, so "hear this word" is a question that source almost never answers.
 *
 * So the decision (owner, 2026-09-05) is the platform's own speech synthesis:
 * every word, no download, no network, and nothing new to ship. What it is NOT
 * is a native speaker, and the screen must never imply otherwise - it is a
 * reading aid, and it is labelled as one.
 *
 * The catch is that a Japanese voice is a Windows language-pack component, not
 * a given: the development machine has en-US and ru-RU installed and no
 * Japanese voice at all. That is the normal case to design for, not an error
 * to report: the control is absent, and the reason plus the fix are one hover
 * away (constitution IV).
 *
 * The voice CHOICE is a pure function over the installed list, so it is
 * testable without a sound card; the COM call behind it is as thin as it can
 * be made.
 */
#pragma once

#include <optional>
#include <string>
#include <vector>

namespace KaiwaUI::Speech
{

/// One installed voice, as the platform describes it.
struct Voice
{
    std::string name;    ///< "Microsoft Haruka Desktop"
    std::string culture; ///< "ja-JP", "en-US", ...
};

/**
 * @brief Pick the voice to speak Japanese with, or nothing.
 *
 * Matches on the LANGUAGE half of the culture tag ("ja"), because ja-JP is the
 * only Japanese locale in practice but the tag's shape is the platform's, not
 * ours. Never falls back to another language: an English voice reading kana is
 * not a degraded Japanese voice, it is a wrong answer said confidently.
 */
std::optional<Voice> pickJapaneseVoice(const std::vector<Voice> &installed);

/// What the card says when there is no Japanese voice: the fact, then the fix.
std::string noVoiceMessage();

/// The label under a spoken word. Never "pronunciation" - this is a
/// synthesiser, and the learner is owed that distinction.
const char *synthesisedLabel();

/* ── The platform half. No-ops on a build without Windows speech. ──────── */

/// Every voice the platform reports. Empty when speech is unavailable.
std::vector<Voice> installedVoices();

/// True when a Japanese voice exists, so the caller can hide the control
/// rather than offer a dead one.
///
/// BLOCKS: it initialises COM and enumerates every installed voice. Never
/// call it from a draw path - see @ref japaneseVoiceAvailability.
bool japaneseVoiceAvailable();

/// The cached answer to @ref japaneseVoiceAvailable.
enum class VoiceAvailability
{
    Unknown, ///< Not asked yet. Draw no audio control; do not block to find out.
    Present,
    Absent
};

/// Non-blocking read of the cached answer. Safe on the UI thread, and the
/// only version that belongs there.
VoiceAvailability japaneseVoiceAvailability();

/// Compute and cache it. Call once at startup, OFF the UI thread: this is the
/// COM apartment setup and voice enumeration that must not happen in a frame.
void primeJapaneseVoiceAvailability();

/**
 * @brief Speak @p utf8 with the Japanese voice, without blocking the UI.
 *
 * @return false when there is no Japanese voice or the platform refused. A
 *         false return is not an error to swallow: the caller says so.
 */
bool speakJapanese(const std::string &utf8);

/// Stop whatever is being spoken. Safe to call when nothing is.
void stopSpeaking();

} // namespace KaiwaUI::Speech
