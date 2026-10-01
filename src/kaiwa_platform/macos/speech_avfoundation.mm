/// @file speech_avfoundation.mm
/// @brief Speech on macOS through AVSpeechSynthesizer (spec 028 T041,
/// research R15; spec 032 T033).
///
/// The installed voices are [AVSpeechSynthesisVoice speechVoices]; a voice is
/// named by its identifier, its culture is its language ("ja-JP"). Without a
/// Japanese voice the reason is "no-japanese-voice", and the card says where
/// in System Settings to add one (voice.lua's guidance).

#include "kaiwa/platform/speech.hh"
#include "macos_internal.hh"

#import <AVFoundation/AVFoundation.h>

#include "logger/log.hpp"

#include <string>
#include <vector>

namespace Kaiwa::Platform
{

namespace
{
/// Created on first use, on the main thread, and kept: speaking stops when
/// the synthesizer is released.
AVSpeechSynthesizer *g_synthesizer = nil;

AVSpeechSynthesizer *synthesizer()
{
    if (g_synthesizer == nil)
    {
        g_synthesizer = [[AVSpeechSynthesizer alloc] init];
    }
    return g_synthesizer;
}

bool isJapanese(const std::string &language)
{
    return language.size() >= 2 && language.compare(0, 2, "ja") == 0 &&
           (language.size() == 2 || language[2] == '-' || language[2] == '_');
}
} // namespace

namespace Speech
{
std::vector<Voice> voices()
{
    std::vector<Voice> out;
    @autoreleasepool
    {
        for (AVSpeechSynthesisVoice *voice in [AVSpeechSynthesisVoice speechVoices])
        {
            out.push_back({std::string(voice.identifier.UTF8String), std::string(voice.language.UTF8String)});
        }
    }
    return out;
}

bool speak(const std::string &text, const std::string &voiceName)
{
    @autoreleasepool
    {
        AVSpeechSynthesisVoice *voice =
            [AVSpeechSynthesisVoice voiceWithIdentifier:[NSString stringWithUTF8String:voiceName.c_str()]];
        if (voice == nil)
        {
            LOG_INFO("Speech: no voice {}\n", voiceName);
            return false;
        }
        AVSpeechUtterance *utterance =
            [AVSpeechUtterance speechUtteranceWithString:[NSString stringWithUTF8String:text.c_str()]];
        utterance.voice = voice;
        [synthesizer() speakUtterance:utterance];
        return true;
    }
}

void stop()
{
    if (g_synthesizer != nil)
    {
        [g_synthesizer stopSpeakingAtBoundary:AVSpeechBoundaryImmediate];
    }
}

ServiceState state()
{
    return reason().empty() ? ServiceState::Ready : ServiceState::Unavailable;
}

std::string reason()
{
    for (const auto &voice : voices())
    {
        if (isJapanese(voice.culture))
        {
            return "";
        }
    }
    return "no-japanese-voice";
}
} // namespace Speech

ServiceChoice MacOS::speechChoice()
{
    const std::string why = Speech::reason();
    return {"Speech", "avspeechsynthesizer", why.empty() ? ServiceState::Ready : ServiceState::Unavailable,
            why.empty() ? "a Japanese voice is installed" : why};
}

} // namespace Kaiwa::Platform
