/**
 * @file voice_setup.hpp
 * @brief The Japanese-voice helper, as the shells see it (spec 022, US5).
 *
 * A thin front for the `SpeechVoice` Lua module, which owns the policy: what
 * the three states mean, what the user is told, and which action follows.
 * Everything here forwards; nothing decides.
 *
 * The states, and why there are three rather than two: Windows keeps voices
 * in two registry stores and they hold different sets, so a PC can HAVE a
 * Japanese voice that KaiwaLens cannot reach. Sending that user off to
 * download something they already own would be the obvious wrong answer.
 */
#pragma once

#include "kaiwa_api.hpp"

#include <string>

namespace Kaiwa::Speech
{

/// What this PC can do, and what to say about it.
struct VoiceSetup
{
    /// "ready" | "hidden" | "missing" — see the Lua module.
    std::string status;
    /// The sentence to show the user, in their words.
    std::string message;
    /// The button that acts on it; empty when there is nothing to do.
    std::string actionLabel;

    bool ready() const
    {
        return status == "ready";
    }
    bool actionable() const
    {
        return !actionLabel.empty();
    }
};

/// Ask the system. Cheap enough to call when a screen opens, not per frame.
KAIWA_API VoiceSetup japaneseVoiceSetup();

/// Do whatever this PC needs: install the voice, or make an installed one
/// visible. Both raise a Windows administrator prompt the user may refuse.
///
/// @return the sentence to show. The work happens in another process that
///         this one cannot watch, so the wording promises a prompt and a
///         restart, never a finished installation.
KAIWA_API std::string runJapaneseVoiceSetup();

/// Open the Windows language settings page. No elevation, no promises.
KAIWA_API bool openLanguageSettings();

/// Every voice the two stores hold, for the log.
KAIWA_API std::string describeVoices();

} // namespace Kaiwa::Speech
