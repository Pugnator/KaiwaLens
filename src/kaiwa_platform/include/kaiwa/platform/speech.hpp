/// @file speech.hpp
/// @brief The system's speech synthesis (spec 026 R10). Which voice speaks
/// Japanese is the application's choice (KaiwaUI::Speech::pickJapaneseVoice);
/// this is only what is installed and how to use it.
#pragma once

#include "kaiwa/platform/events.hpp"

#include <string>
#include <vector>

namespace Kaiwa::Platform::Speech
{

struct Voice
{
    std::string name;    ///< the system's name for it
    std::string culture; ///< "ja-JP", "en-US": language-REGION
};

/// Every voice the system has; empty when it has no speech service.
std::vector<Voice> voices();

/// Say @p text with @p voiceName, without waiting for it to finish.
bool speak(const std::string &text, const std::string &voiceName);
void stop();

/// Unavailable reasons: "no-speech-service", "no-japanese-voice".
ServiceState state();
std::string reason();

} // namespace Kaiwa::Platform::Speech
