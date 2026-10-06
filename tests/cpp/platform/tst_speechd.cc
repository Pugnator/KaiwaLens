/**
 * @file tst_speechd.cc
 * @brief Speech on Linux through speech-dispatcher (spec 026 T083, spec 032
 *        T016), against a stand-in for its client library.
 *
 * The real library is opened at run time; Speechd::setLibraryForTests puts
 * a table of fake functions in its place, so every case - no service, no
 * Japanese voice, a Japanese voice in a module that is not the current one
 * - runs without a sound card or a speech-dispatcher.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/speech.hh"
#include "linux/speechd.hh"

#include <cstdlib>
#include <cstring>
#include <map>
#include <string>
#include <vector>

using namespace Kaiwa::Platform;

namespace
{
// The fake speech-dispatcher's state.
struct Fake
{
    bool answers = true;                                                             ///< spd_open2 gives a connection
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> modules; ///< module -> {name, language}
    std::string module;                                                              ///< the current output module
    std::string voice;
    std::string said;
    int32_t cancels = 0;
} g_fake;

Speechd::SpdConnection *const kConnection = reinterpret_cast<Speechd::SpdConnection *>(0x1);

char *copy(const std::string &s)
{
    // NOLINTNEXTLINE(cppcoreguidelines-no-malloc) freed by the fake's own free_*
    char *out = static_cast<char *>(std::malloc(s.size() + 1));
    std::memcpy(out, s.c_str(), s.size() + 1);
    return out;
}

Speechd::SpdConnection *fakeOpen(const char *, const char *, const char *, int32_t, void *, int32_t, char **error)
{
    if (!g_fake.answers)
    {
        *error = copy("could not connect");
        return nullptr;
    }
    return kConnection;
}

void fakeClose(Speechd::SpdConnection *)
{
}

char **fakeModules(Speechd::SpdConnection *)
{
    auto **list = static_cast<char **>(std::calloc(g_fake.modules.size() + 1, sizeof(char *))); // NOLINT
    std::size_t i = 0;
    for (const auto &[name, voices] : g_fake.modules)
    {
        list[i++] = copy(name);
    }
    return list;
}

void freeModules(char **list)
{
    for (char **m = list; *m != nullptr; ++m)
    {
        std::free(*m); // NOLINT(cppcoreguidelines-no-malloc)
    }
    std::free(list); // NOLINT(cppcoreguidelines-no-malloc)
}

int32_t fakeSetModule(Speechd::SpdConnection *, const char *module)
{
    if (g_fake.modules.count(module) == 0)
    {
        return -1;
    }
    g_fake.module = module;
    return 0;
}

Speechd::SpdVoice **fakeVoices(Speechd::SpdConnection *)
{
    // Only the current module's voices, as speech-dispatcher answers.
    const auto &voices = g_fake.modules[g_fake.module];
    auto **list = static_cast<Speechd::SpdVoice **>(std::calloc(voices.size() + 1, sizeof(void *))); // NOLINT
    for (std::size_t i = 0; i < voices.size(); ++i)
    {
        list[i] = static_cast<Speechd::SpdVoice *>(std::calloc(1, sizeof(Speechd::SpdVoice))); // NOLINT
        list[i]->name = copy(voices[i].first);
        list[i]->language = copy(voices[i].second);
    }
    return list;
}

void freeVoices(Speechd::SpdVoice **list)
{
    for (Speechd::SpdVoice **v = list; *v != nullptr; ++v)
    {
        std::free((*v)->name);     // NOLINT(cppcoreguidelines-no-malloc)
        std::free((*v)->language); // NOLINT(cppcoreguidelines-no-malloc)
        std::free(*v);             // NOLINT(cppcoreguidelines-no-malloc)
    }
    std::free(list); // NOLINT(cppcoreguidelines-no-malloc)
}

int32_t fakeSetVoice(Speechd::SpdConnection *, const char *voice)
{
    g_fake.voice = voice;
    return 0;
}

int32_t fakeSetLanguage(Speechd::SpdConnection *, const char *)
{
    return 0;
}

int32_t fakeSay(Speechd::SpdConnection *, int32_t, const char *text)
{
    g_fake.said = g_fake.module + "/" + g_fake.voice + ": " + text;
    return 1;
}

int32_t fakeCancel(Speechd::SpdConnection *)
{
    ++g_fake.cancels;
    return 0;
}

const Speechd::Api kFakeApi = []
{
    Speechd::Api a;
    a.spd_open2 = fakeOpen;
    a.spd_close = fakeClose;
    a.spd_list_modules = fakeModules;
    a.free_spd_modules = freeModules;
    a.spd_set_output_module = fakeSetModule;
    a.spd_list_synthesis_voices = fakeVoices;
    a.free_spd_voices = freeVoices;
    a.spd_set_synthesis_voice = fakeSetVoice;
    a.spd_set_language = fakeSetLanguage;
    a.spd_say = fakeSay;
    a.spd_cancel = fakeCancel;
    return a;
}();

class SpeechDispatcher : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        g_fake = Fake{};
        Speechd::setLibraryForTests(&kFakeApi);
    }
    void TearDown() override
    {
        Speechd::setLibraryForTests(nullptr);
    }
};
} // namespace

TEST_F(SpeechDispatcher, NoServiceIsSaidSo)
{
    g_fake.answers = false;
    EXPECT_TRUE(Speech::voices().empty());
    EXPECT_EQ(Speech::state(), ServiceState::Unavailable);
    EXPECT_EQ(Speech::reason(), "no-speech-service");
    EXPECT_FALSE(
        Speech::speak("\xE3\x81\x93\xE3\x82\x93\xE3\x81\xAB\xE3\x81\xA1\xE3\x81\xAF", "openjtalk:mei")); // こんにちは
}

TEST_F(SpeechDispatcher, VoicesWithoutJapaneseAreSaidSo)
{
    g_fake.modules["espeak-ng"] = {{"english", "en"}, {"german", "de"}};
    EXPECT_EQ(Speech::voices().size(), 2u);
    EXPECT_EQ(Speech::state(), ServiceState::Unavailable);
    EXPECT_EQ(Speech::reason(), "no-japanese-voice");
}

TEST_F(SpeechDispatcher, AJapaneseVoiceInAnotherModuleSpeaksAndStops)
{
    // The Japanese voice is not in the first module: every module is asked.
    g_fake.modules["espeak-ng"] = {{"english", "en"}};
    g_fake.modules["openjtalk"] = {{"mei", "ja"}};
    const auto voices = Speech::voices();
    ASSERT_EQ(voices.size(), 2u);
    EXPECT_EQ(Speech::state(), ServiceState::Ready);
    EXPECT_EQ(Speech::reason(), "");

    std::string japanese;
    for (const auto &v : voices)
    {
        japanese = v.culture == "ja" ? v.name : japanese;
    }
    ASSERT_EQ(japanese, "openjtalk:mei");
    g_fake.module = "espeak-ng";                          // whatever was current before
    const std::string nihon = "\xE6\x97\xA5\xE6\x9C\xAC"; // 日本
    EXPECT_TRUE(Speech::speak(nihon, japanese));
    EXPECT_EQ(g_fake.said, "openjtalk/mei: " + nihon);
    Speech::stop();
    EXPECT_EQ(g_fake.cancels, 1);
}
