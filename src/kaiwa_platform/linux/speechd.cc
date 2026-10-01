/// @file speechd.cc
/// @brief Speech on Linux through speech-dispatcher (spec 026 T083,
/// research R10; spec 032 T016).
///
/// speech-dispatcher lists the voices of its current output module only,
/// so every module is asked in turn and a voice is named "module:voice";
/// speak() switches to that module before it speaks. Without the library,
/// or without a running speech-dispatcher, the reason is
/// "no-speech-service"; with voices but none in Japanese,
/// "no-japanese-voice". The card turns either into what to install
/// (voice.lua's guidance).

#include "speechd.hh"

#include "kaiwa/platform/speech.hh"
#include "linux_internal.hh"
#include "logger/log.hpp"

#include <dlfcn.h>

#include <chrono>
#include <cstdlib>
#include <mutex>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

namespace
{
std::mutex g_mutex;
Speechd::Api g_library;
const Speechd::Api *g_api = nullptr; ///< the library's table, or a test's
bool g_apiTried = false;
std::string g_loadError;
Speechd::SpdConnection *g_connection = nullptr;
bool g_listed = false;
std::vector<Speech::Voice> g_voices;
std::string g_reason = "no-speech-service";

template <typename Fn> bool load(void *handle, Fn &fn, const char *name)
{
    void *symbol = dlsym(handle, name);
    if (symbol == nullptr)
    {
        g_loadError = std::string("libspeechd.so.2 has no ") + name;
        return false;
    }
    // A function pointer from dlsym's object pointer, as POSIX means it.
    fn = reinterpret_cast<Fn>(symbol);
    return true;
}

/// The table, loaded on first use; nullptr when the library is not there.
/// Under g_mutex.
const Speechd::Api *api()
{
    if (g_api != nullptr || g_apiTried)
    {
        return g_api;
    }
    g_apiTried = true;
    void *handle = dlopen("libspeechd.so.2", RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr)
    {
        // Under g_mutex, the only dlopen here: dlerror reads its own failure.
        const char *why = dlerror(); // NOLINT(concurrency-mt-unsafe)
        g_loadError = why != nullptr ? why : "libspeechd.so.2 cannot be loaded";
        LOG_INFO("Speech: speech-dispatcher's library is not there: {}\n", g_loadError);
        return nullptr;
    }
    Speechd::Api &a = g_library;
    const bool ok = load(handle, a.spd_open2, "spd_open2") && load(handle, a.spd_close, "spd_close") &&
                    load(handle, a.spd_list_modules, "spd_list_modules") &&
                    load(handle, a.free_spd_modules, "free_spd_modules") &&
                    load(handle, a.spd_set_output_module, "spd_set_output_module") &&
                    load(handle, a.spd_list_synthesis_voices, "spd_list_synthesis_voices") &&
                    load(handle, a.free_spd_voices, "free_spd_voices") &&
                    load(handle, a.spd_set_synthesis_voice, "spd_set_synthesis_voice") &&
                    load(handle, a.spd_set_language, "spd_set_language") && load(handle, a.spd_say, "spd_say") &&
                    load(handle, a.spd_cancel, "spd_cancel");
    if (!ok)
    {
        LOG_INFO("Speech: {}\n", g_loadError);
        return nullptr;
    }
    g_api = &g_library;
    return g_api;
}

/// The connection, opened on first use (speech-dispatcher is started on
/// demand by the library). Under g_mutex.
Speechd::SpdConnection *connection(const Speechd::Api &a)
{
    if (g_connection == nullptr)
    {
        char *error = nullptr;
        g_connection =
            a.spd_open2("KaiwaLens", "speech", nullptr, Speechd::kModeSingle, nullptr, /*autospawn=*/1, &error);
        if (g_connection == nullptr)
        {
            LOG_INFO("Speech: speech-dispatcher did not answer: {}\n", error != nullptr ? error : "no reason given");
        }
        // NOLINTNEXTLINE(cppcoreguidelines-no-malloc) the library's own allocation
        std::free(error);
    }
    return g_connection;
}

bool isJapanese(const std::string &language)
{
    return language.size() >= 2 && (language[0] == 'j' || language[0] == 'J') &&
           (language[1] == 'a' || language[1] == 'A') &&
           (language.size() == 2 || language[2] == '-' || language[2] == '_');
}

/// Every module's voices, once. Under g_mutex.
void listVoices()
{
    if (g_listed)
    {
        return;
    }
    g_listed = true;
    g_voices.clear();
    const Speechd::Api *a = api();
    Speechd::SpdConnection *c = a != nullptr ? connection(*a) : nullptr;
    if (c == nullptr)
    {
        g_reason = "no-speech-service";
        return;
    }
    if (char **modules = a->spd_list_modules(c))
    {
        for (char **m = modules; *m != nullptr; ++m)
        {
            if (a->spd_set_output_module(c, *m) != 0)
            {
                continue;
            }
            if (Speechd::SpdVoice **voices = a->spd_list_synthesis_voices(c))
            {
                for (Speechd::SpdVoice **v = voices; *v != nullptr; ++v)
                {
                    if ((*v)->name != nullptr && (*v)->language != nullptr)
                    {
                        g_voices.push_back({std::string(*m) + ":" + (*v)->name, (*v)->language});
                    }
                }
                a->free_spd_voices(voices);
            }
        }
        a->free_spd_modules(modules);
    }
    bool japanese = false;
    for (const auto &v : g_voices)
    {
        japanese = japanese || isJapanese(v.culture);
    }
    g_reason = japanese ? "" : "no-japanese-voice";
    LOG_INFO("Speech: speech-dispatcher has {} voice(s){}\n", g_voices.size(),
             japanese ? ", Japanese among them" : ", none in Japanese");
}
} // namespace

namespace Speechd
{
void setLibraryForTests(const Api *testApi)
{
    std::lock_guard lock(g_mutex);
    if (g_connection != nullptr && g_api != nullptr)
    {
        g_api->spd_close(g_connection);
    }
    g_connection = nullptr;
    g_api = testApi;
    g_apiTried = testApi != nullptr;
    g_listed = false;
    g_voices.clear();
    g_reason = "no-speech-service";
}
} // namespace Speechd

namespace Speech
{
std::vector<Voice> voices()
{
    std::lock_guard lock(g_mutex);
    listVoices();
    return g_voices;
}

bool speak(const std::string &text, const std::string &voiceName)
{
    std::lock_guard lock(g_mutex);
    listVoices();
    const Speechd::Api *a = api();
    Speechd::SpdConnection *c = a != nullptr ? connection(*a) : nullptr;
    const std::size_t colon = voiceName.find(':');
    if (c == nullptr || colon == std::string::npos)
    {
        return false;
    }
    const std::string module = voiceName.substr(0, colon);
    const std::string voice = voiceName.substr(colon + 1);
    const auto started = std::chrono::steady_clock::now();
    const bool ready = a->spd_set_output_module(c, module.c_str()) == 0 &&
                       a->spd_set_synthesis_voice(c, voice.c_str()) == 0 && a->spd_set_language(c, "ja") == 0;
    const bool said = ready && a->spd_say(c, Speechd::kPriorityText, text.c_str()) >= 0;
    // SC-004 (spec 032): the hand-off to speech-dispatcher, timed. When the
    // sound starts after it is the owner's ear on the laptop (spec 026 T088):
    // the library tells that only through callbacks inside its connection.
    LOG_INFO("Speech: {} to speech-dispatcher in {} ms ({})\n", said ? "handed" : "NOT handed",
             std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count(),
             voiceName);
    return said;
}

void stop()
{
    std::lock_guard lock(g_mutex);
    if (g_connection != nullptr && g_api != nullptr)
    {
        (void)g_api->spd_cancel(g_connection);
    }
}

ServiceState state()
{
    std::lock_guard lock(g_mutex);
    listVoices();
    return g_reason.empty() ? ServiceState::Ready : ServiceState::Unavailable;
}

std::string reason()
{
    std::lock_guard lock(g_mutex);
    listVoices();
    return g_reason;
}
} // namespace Speech

ServiceChoice Linux::speechChoice()
{
    // Logged at start, before any window: speech-dispatcher is not woken
    // for it. Asked on first use (the card's voice check runs on a thread),
    // and --log-session asks through voices().
    std::lock_guard lock(g_mutex);
    if (!g_listed)
    {
        return {"Speech", "speech-dispatcher", ServiceState::Unavailable, "not asked yet: asked on first use"};
    }
    const ServiceState s = g_reason.empty() ? ServiceState::Ready : ServiceState::Unavailable;
    return {"Speech", "speech-dispatcher", s, s == ServiceState::Ready ? "a Japanese voice is installed" : g_reason};
}

} // namespace Kaiwa::Platform
