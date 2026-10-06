/**
 * @file speech.cc
 * @brief Voice choice, and what the card says about it — spec 022, US5.
 *
 * Pure: no system call, so cpp_tests checks it on every system. Asking the
 * system which voices exist and speaking is speech_system.cc, through the
 * platform (spec 026 T021: SAPI5 on Windows, speech-dispatcher on Linux).
 */
#include "speech.hh"
#include "ui_text.hh"

#include <cstdint>
#include <algorithm>
#include <cctype>

namespace KaiwaUI::Speech
{
namespace
{
std::string lower(std::string s)
{
    for (auto &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<uint8_t>(c)));
    }
    return s;
}

/// The language subtag: "ja-JP" -> "ja". Culture tags vary by platform and by
/// voice vendor; the language never does.
std::string languageOf(const std::string &culture)
{
    const std::string lowered = lower(culture);
    const std::size_t dash = lowered.find_first_of("-_");
    return dash == std::string::npos ? lowered : lowered.substr(0, dash);
}
} // namespace

std::optional<Voice> pickJapaneseVoice(const std::vector<Voice> &installed)
{
    for (const auto &v : installed)
    {
        if (languageOf(v.culture) == "ja")
        {
            return v;
        }
    }
    // No fallback, on purpose. An English voice reading kana is not a worse
    // Japanese voice; it is a wrong answer delivered confidently, and the
    // learner has no way to know.
    return std::nullopt;
}

std::string noVoiceMessage()
{
    return KaiwaUI::Text::tr("card.voice.missing");
}

const char *synthesisedLabel()
{
    // Not "pronunciation": this is a synthesiser, and saying otherwise would
    // present a computer's guess as a native speaker's.
    return KaiwaUI::Text::tr("card.voice.computer");
}

} // namespace KaiwaUI::Speech
