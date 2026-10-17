/// @file speech_sapi.cc
/// @brief The system's speech on Windows: SAPI5, moved from kaiwa_app's
/// speech.cc (spec 026 T021). Which voice speaks Japanese is still the
/// application's choice (KaiwaUI::Speech::pickJapaneseVoice); this lists
/// what is installed and speaks with the voice it is given.

#include "kaiwa/platform/speech.hh"
#include "win32_internal.hh"

// sapi.h wants these before it will define the interfaces.
#include <objbase.h>
#include <sapi.h>

#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

namespace Kaiwa::Platform::Speech
{

namespace
{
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
        out = Win32::narrow(value);
        CoTaskMemFree(value);
    }
    attrs->Release();
    return out;
}

/// SAPI reports the language as a hex LCID list ("411" is Japanese), not as a
/// culture tag. Translate it into one so the application's choice can stay a
/// plain function over strings that a test can build by hand.
///
/// `GetLocaleInfoW(LOCALE_SISO639LANGNAME)` rather than `LCIDToLocaleName`:
/// the latter is not declared at this SDK's _WIN32_WINNT level, and the ISO
/// language name ("ja") is precisely what the choice matches on anyway.
std::string cultureFromSapiLanguage(const std::string &lcidHex)
{
    // A voice may claim several languages, separated by ';'. The first is its
    // primary one, which is the one worth speaking Japanese with.
    const std::string first = lcidHex.substr(0, lcidHex.find(';'));
    uint32_t lcid = 0;
    try
    {
        lcid = static_cast<uint32_t>(std::stoul(first, nullptr, 16));
    }
    catch (...)
    {
        return {};
    }
    WCHAR iso[16] = {};
    if (GetLocaleInfoW(static_cast<LCID>(lcid), LOCALE_SISO639LANGNAME, iso, 16) > 0)
    {
        return Win32::narrow(iso);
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

/// SAPI lives on one thread of its own. A COM object belongs to the apartment
/// that created it, and dies with that thread: the voice used to be made on
/// whichever thread asked first, the start-up warm-up, which then exited and
/// left every later press speaking into nothing.
struct SapiThread
{
    std::mutex mutex;
    std::condition_variable wake;
    std::deque<std::function<void()>> work;
    std::thread thread;
    ISpVoice *voice = nullptr;

    SapiThread()
    {
        thread = std::thread(
            [this]
            {
                const HRESULT init = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
                if (SUCCEEDED(init) && FAILED(CoCreateInstance(CLSID_SpVoice, nullptr, CLSCTX_ALL, IID_ISpVoice,
                                                               reinterpret_cast<void **>(&voice))))
                {
                    voice = nullptr;
                }
                for (;;)
                {
                    std::function<void()> next;
                    {
                        std::unique_lock lock(mutex);
                        wake.wait(lock, [this] { return !work.empty(); });
                        next = std::move(work.front());
                        work.pop_front();
                    }
                    next();
                }
            });
        // Never joined: the process ends it, and the voice with it.
        thread.detach();
    }

    /// Runs `fn(voice)` on the SAPI thread and returns its answer.
    template <typename R, typename F> R call(F fn)
    {
        auto done = std::make_shared<std::promise<R>>();
        std::future<R> answer = done->get_future();
        {
            std::lock_guard lock(mutex);
            work.push_back([this, fn, done] { done->set_value(fn(voice)); });
        }
        wake.notify_one();
        return answer.get();
    }
};

SapiThread &sapi()
{
    static SapiThread *instance = new SapiThread;
    return *instance;
}
} // namespace

std::vector<Voice> voices()
{
    return sapi().call<std::vector<Voice>>(
        [](ISpVoice *voice)
        {
            std::vector<Voice> out;
            if (voice == nullptr)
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
        });
}

bool speak(const std::string &text, const std::string &voiceName)
{
    if (text.empty())
    {
        return false;
    }
    return sapi().call<bool>(
        [text, voiceName](ISpVoice *voice)
        {
            if (voice == nullptr)
            {
                return false;
            }

            // Bind the chosen voice by name. Without this SAPI speaks with the
            // system default, which on a machine with an English default would read
            // Japanese text as if it were English.
            ISpObjectToken *token = nullptr;
            const std::wstring wanted = Win32::widen(voiceName);
            IEnumSpObjectTokens *tokens = enumerateVoices();
            if (tokens != nullptr)
            {
                ISpObjectToken *candidate = nullptr;
                while (tokens->Next(1, &candidate, nullptr) == S_OK && candidate != nullptr)
                {
                    if (Win32::widen(attribute(candidate, L"Name")) == wanted)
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
            const HRESULT hr = voice->Speak(Win32::widen(text).c_str(), SPF_ASYNC | SPF_PURGEBEFORESPEAK, nullptr);
            return SUCCEEDED(hr);
        });
}

void stop()
{
    sapi().call<bool>(
        [](ISpVoice *voice)
        {
            if (voice != nullptr)
            {
                voice->Speak(nullptr, SPF_PURGEBEFORESPEAK, nullptr);
            }
            return true;
        });
}

ServiceState state()
{
    return sapi().call<bool>([](ISpVoice *voice) { return voice != nullptr; }) ? ServiceState::Ready
                                                                               : ServiceState::Unavailable;
}

std::string reason()
{
    return state() == ServiceState::Ready ? std::string() : std::string("no-speech-service");
}

} // namespace Kaiwa::Platform::Speech
