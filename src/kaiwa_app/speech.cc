/**
 * @file speech.cc
 * @brief Voice choice (pure) and SAPI5 playback (thin) — spec 022, US5.
 *
 * SAPI5 rather than Media Foundation or a bundled decoder: nothing to ship,
 * nothing to download, no network, and it can say any word rather than the
 * 2.5% of sentences the audio dictionary happens to cover.
 */
#include "speech.hpp"

#include <algorithm>
#include <atomic>
#include <cctype>

#ifdef _WIN32
#include <windows.h>
// sapi.h wants these before it will define the interfaces.
#include <objbase.h>
#include <sapi.h>
#include <atomic>
#include <mutex>
#endif

namespace KaiwaUI::Speech
{
namespace
{
std::string lower(std::string s)
{
    for (auto &c : s)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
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
    return "No Japanese voice is installed on this PC. Add one in Windows Settings > Time & language > Language & "
           "region > Japanese > Language options > Speech, then restart KaiwaLens.";
}

namespace
{
/// 0 unknown, 1 present, 2 absent. Written once by the priming thread, read
/// every frame by the card.
std::atomic<int> g_availability{0};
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

const char *synthesisedLabel()
{
    // Not "pronunciation": this is a synthesiser, and saying otherwise would
    // present a computer's guess as a native speaker's.
    return "computer voice";
}

#ifdef _WIN32
namespace
{
std::wstring widen(const std::string &utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    const int need = MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(need), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), out.data(), need);
    return out;
}

std::string narrow(const wchar_t *wide)
{
    if (wide == nullptr || *wide == L'\0')
    {
        return {};
    }
    const int len = static_cast<int>(wcslen(wide));
    const int need = WideCharToMultiByte(CP_UTF8, 0, wide, len, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(need), '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, len, out.data(), need, nullptr, nullptr);
    return out;
}

/// One voice's descriptive attribute, e.g. "Name" or "Language".
std::string attribute(ISpObjectToken *token, const wchar_t *key)
{
    if (token == nullptr)
    {
        return {};
    }
    ISpDataKey *attrs = nullptr;
    if (FAILED(token->OpenKey(L"Attributes", &attrs)) || attrs == nullptr)
    {
        return {};
    }
    WCHAR *value = nullptr;
    std::string out;
    if (SUCCEEDED(attrs->GetStringValue(key, &value)) && value != nullptr)
    {
        out = narrow(value);
        CoTaskMemFree(value);
    }
    attrs->Release();
    return out;
}

/// SAPI reports the language as a hex LCID list ("411" is Japanese), not as a
/// culture tag. Translate it into one so `pickJapaneseVoice` can stay a plain
/// function over strings that a test can build by hand.
///
/// `GetLocaleInfoW(LOCALE_SISO639LANGNAME)` rather than `LCIDToLocaleName`:
/// the latter is not declared at this SDK's _WIN32_WINNT level, and the ISO
/// language name ("ja") is precisely what the choice matches on anyway.
std::string cultureFromSapiLanguage(const std::string &lcidHex)
{
    // A voice may claim several languages, separated by ';'. The first is its
    // primary one, which is the one worth speaking Japanese with.
    const std::string first = lcidHex.substr(0, lcidHex.find(';'));
    unsigned long lcid = 0;
    try
    {
        lcid = std::stoul(first, nullptr, 16);
    }
    catch (...)
    {
        return {};
    }
    WCHAR iso[16] = {};
    if (GetLocaleInfoW(static_cast<LCID>(lcid), LOCALE_SISO639LANGNAME, iso, 16) > 0)
    {
        return narrow(iso);
    }
    return {};
}

/// The installed voices, as SAPI's own object-token category.
///
/// sphelper.h's `SpEnumTokens` would be one line, but that header is a C++
/// convenience the MinGW SAPI SDK does not ship. This is what it wraps.
IEnumSpObjectTokens *enumerateVoices()
{
    ISpObjectTokenCategory *category = nullptr;
    if (FAILED(CoCreateInstance(CLSID_SpObjectTokenCategory, nullptr, CLSCTX_ALL, IID_ISpObjectTokenCategory,
                                reinterpret_cast<void **>(&category))) ||
        category == nullptr)
    {
        return nullptr;
    }
    IEnumSpObjectTokens *tokens = nullptr;
    if (FAILED(category->SetId(SPCAT_VOICES, FALSE)) || FAILED(category->EnumTokens(nullptr, nullptr, &tokens)))
    {
        tokens = nullptr;
    }
    category->Release();
    return tokens;
}

/// COM on this thread, initialised once and left initialised: the voice is
/// created lazily and outlives any one call.
struct SapiVoice
{
    ISpVoice *voice = nullptr;
    bool tried = false;
    std::mutex mutex;

    ISpVoice *get()
    {
        if (voice != nullptr || tried)
        {
            return voice;
        }
        tried = true;
        // COINIT_APARTMENTTHREADED matches the rest of the app's UI thread
        // usage; an already-initialised apartment returns S_FALSE, which is
        // success and must not be treated as failure.
        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (FAILED(init) && init != RPC_E_CHANGED_MODE)
        {
            return nullptr;
        }
        if (FAILED(
                CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice, reinterpret_cast<void **>(&voice))))
        {
            voice = nullptr;
        }
        return voice;
    }
};

SapiVoice &sapi()
{
    static SapiVoice instance;
    return instance;
}
} // namespace

std::vector<Voice> installedVoices()
{
    std::vector<Voice> out;
    auto &s = sapi();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.get() == nullptr)
    {
        return out;
    }

    IEnumSpObjectTokens *tokens = enumerateVoices();
    if (tokens == nullptr)
    {
        return out;
    }
    ISpObjectToken *token = nullptr;
    while (tokens->Next(1, &token, nullptr) == S_OK && token != nullptr)
    {
        Voice v;
        v.name = attribute(token, L"Name");
        v.culture = cultureFromSapiLanguage(attribute(token, L"Language"));
        if (!v.name.empty())
        {
            out.push_back(std::move(v));
        }
        token->Release();
        token = nullptr;
    }
    tokens->Release();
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

    auto &s = sapi();
    std::lock_guard<std::mutex> lock(s.mutex);
    ISpVoice *voice = s.get();
    if (voice == nullptr)
    {
        return false;
    }

    // Bind the chosen voice by name. Without this SAPI speaks with the
    // system default, which on a machine with an English default would read
    // Japanese text as if it were English.
    ISpObjectToken *token = nullptr;
    const std::wstring wanted = widen(chosen->name);
    IEnumSpObjectTokens *tokens = enumerateVoices();
    if (tokens != nullptr)
    {
        ISpObjectToken *candidate = nullptr;
        while (tokens->Next(1, &candidate, nullptr) == S_OK && candidate != nullptr)
        {
            if (widen(attribute(candidate, L"Name")) == wanted)
            {
                token = candidate;
                break;
            }
            candidate->Release();
            candidate = nullptr;
        }
        tokens->Release();
    }
    if (token != nullptr)
    {
        voice->SetVoice(token);
        token->Release();
    }

    // ASYNC so a click never stalls a frame; PURGEBEFORESPEAK so a second
    // click interrupts the first rather than queueing behind it.
    const HRESULT hr = voice->Speak(widen(utf8).c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
    return SUCCEEDED(hr);
}

void stopSpeaking()
{
    auto &s = sapi();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (s.voice != nullptr)
    {
        s.voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
    }
}

#else // !_WIN32

std::vector<Voice> installedVoices()
{
    return {};
}
bool japaneseVoiceAvailable()
{
    return false;
}
bool speakJapanese(const std::string &)
{
    return false;
}
void stopSpeaking()
{
}

#endif // _WIN32

} // namespace KaiwaUI::Speech
