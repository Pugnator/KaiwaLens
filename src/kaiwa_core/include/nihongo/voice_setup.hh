/**
 * @file voice_setup.hh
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

#include "kaiwa_api.hh"

#include <string>

namespace Kaiwa::Speech
{

/// What this PC can do, and what to say about it.
struct VoiceSetup
{
    /// "ready" | "hidden" | "missing" — see the Lua module — or "unknown"
    /// when the system could not be asked. The screen words each state
    /// in the learner's language (spec 024).
    std::string status;
    /// The Lua module's sentence for the state, in English: for the log.
    std::string message;
    /// Its English button label; empty when there is nothing to do.
    std::string actionLabel;
    /// On Linux and the Mac: the packages to install ("missing_linux") or
    /// where the manual route is ("missing_linux_manual"); else empty.
    std::string guidance;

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

/// The same on Linux and the Mac (spec 032 T017), from facts the caller
/// has: @p system "linux" or "macos", the platform's speech reason ("" when
/// a Japanese voice is there) and, on Linux, the text of /etc/os-release.
/// SpeechVoice decides the status and what to install; nothing here can be
/// done from inside KaiwaLens, so there is no action.
KAIWA_API VoiceSetup platformVoiceSetup(const std::string &system, const std::string &platformReason,
                                        const std::string &osRelease);

/// Do whatever this PC needs: install the voice, or make an installed one
/// visible. Both raise a Windows administrator prompt the user may refuse.
///
/// @return what happened, as a token: "ready", "unsupported", "refused",
///         "pending_hidden", "pending_missing", or "failed" when the helper
///         itself broke. The screen words it (spec 024). The work happens in
///         another process this one cannot watch, so no token claims a
///         finished installation.
KAIWA_API std::string runJapaneseVoiceSetup();

/// Open the Windows language settings page. No elevation, no promises.
KAIWA_API bool openLanguageSettings();

/// Every voice the two stores hold, for the log.
KAIWA_API std::string describeVoices();

} // namespace Kaiwa::Speech
