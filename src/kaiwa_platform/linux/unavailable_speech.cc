/// @file unavailable_speech.cc
/// @brief Speech on Linux, until it exists (spec 026 T028): no voices,
/// and the contract's own reason, so the card says what it says on a
/// Windows without a speech service. Replaced by speechd.cc (T083).

#include "kaiwa/platform/speech.hpp"
#include "linux_internal.hpp"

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

ServiceChoice Linux::speechChoice()
{
    return {"Speech", "none", Speech::state(), "no-speech-service: speech-dispatcher arrives with spec 026 US5 (T083)"};
}

} // namespace Kaiwa::Platform
