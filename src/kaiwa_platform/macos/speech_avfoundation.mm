/// @file speech_avfoundation.mm
/// @brief Speech on macOS, until it exists (spec 028 T011): no voices, and
/// the contract's own reason, so the card says what it says on a Windows
/// without a speech service. Replaced by AVSpeechSynthesizer (T041).

#include "kaiwa/platform/speech.hh"
#include "macos_internal.hh"

namespace Kaiwa::Platform
{

namespace Speech
{
std::vector<Voice> voices()
{
    return {};
}

bool speak(const std::string &, const std::string &)
{
    return false;
}

void stop()
{
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

std::string reason()
{
    return "no-speech-service";
}
} // namespace Speech

ServiceChoice MacOS::speechChoice()
{
    return {"Speech", "none", Speech::state(), "no-speech-service: AVSpeechSynthesizer arrives with spec 028 T041"};
}

} // namespace Kaiwa::Platform
