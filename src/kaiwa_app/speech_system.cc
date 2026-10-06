/**
 * @file speech_system.cc
 * @brief Saying a word with the system's voice — spec 022 US5, through the
 * platform (spec 026 T021).
 *
 * SAPI5 on Windows rather than Media Foundation or a bundled decoder:
 * nothing to ship, nothing to download, no network, and it can say any word
 * rather than the 2.5% of sentences the audio dictionary happens to cover.
 * speech-dispatcher is the same choice on Linux.
 */
#include "speech.hh"

#include "kaiwa/platform/speech.hh"

#include <cstdint>
#include <atomic>

namespace KaiwaUI::Speech
{
namespace
{
/// 0 unknown, 1 present, 2 absent. Written once by the priming thread, read
/// every frame by the card.
std::atomic<int32_t> g_availability{0};
} // namespace

VoiceAvailability japaneseVoiceAvailability()
{
    switch (g_availability.load(std::memory_order_acquire))
    {
    case 1:
        return VoiceAvailability::Present;
    case 2:
        return VoiceAvailability::Absent;
    default:
        break;
    }
    return VoiceAvailability::Unknown;
}

void primeJapaneseVoiceAvailability()
{
    // japaneseVoiceAvailable() is the blocking one; that is the whole point of
    // calling it here rather than in a frame.
    g_availability.store(japaneseVoiceAvailable() ? 1 : 2, std::memory_order_release);
}

std::vector<Voice> installedVoices()
{
    std::vector<Voice> out;
    for (auto &v : Kaiwa::Platform::Speech::voices())
    {
        out.push_back(Voice{std::move(v.name), std::move(v.culture)});
    }
    return out;
}

bool japaneseVoiceAvailable()
{
    return pickJapaneseVoice(installedVoices()).has_value();
}

bool speakJapanese(const std::string &utf8)
{
    if (utf8.empty())
    {
        return false;
    }
    const auto chosen = pickJapaneseVoice(installedVoices());
    if (!chosen)
    {
        return false;
    }
    return Kaiwa::Platform::Speech::speak(utf8, chosen->name);
}

void stopSpeaking()
{
    Kaiwa::Platform::Speech::stop();
}

} // namespace KaiwaUI::Speech
