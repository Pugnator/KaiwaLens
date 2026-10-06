/**
 * @file tst_refusals.cc
 * @brief Every refusal the platform can report is said in every language,
 *        with what to do, and only once per run (spec 032 T003,
 *        contracts/refusal-codes.md).
 *
 * The phrases are checked in the language files actually compiled in, so a
 * key renamed or dropped from a file fails here, not on a learner's desktop.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/session.hh"
#include "lang_catalog.hh"
#include "lang_table.hh"
#include "refusals.hh"
#include "ui_text.hh"

#include <map>
#include <string>
#include <vector>

using namespace KaiwaUI;
namespace R = Kaiwa::Platform::Refusal;

namespace
{
/// The shipped languages, parsed as the program parses them.
std::map<std::string, Lang::Language> shippedLanguages()
{
    std::map<std::string, Lang::Language> languages;
    const auto *files = Lang::kEmbeddedLanguageFiles;
    for (int32_t pass = 0; pass < 2; ++pass)
    {
        for (std::size_t i = 0; i < Lang::kEmbeddedLanguageFileCount; ++i)
        {
            const auto &f = files[i];
            const bool header = std::string_view(f.area) == "_language";
            if (header == (pass == 0))
            {
                Lang::Language &lang = languages[f.code];
                lang.code = f.code;
                Lang::parseInto(lang, f.area, std::string_view(f.data, f.size));
            }
        }
    }
    return languages;
}

/// The phrase's text in @p lang: a plain phrase, or its first plural form.
std::string textOf(const Lang::Language &lang, std::string_view key)
{
    const auto found = lang.phrases.find(std::string(key));
    if (found == lang.phrases.end())
    {
        return {};
    }
    const Lang::Phrase &p = found->second;
    return p.isPlural() ? p.forms.begin()->second : p.text;
}

class RefusalsTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        Refusals::resetForTests();
    }
    void TearDown() override
    {
        Refusals::resetForTests();
    }
};
} // namespace

TEST_F(RefusalsTest, EveryCodeHasItsPhrasesInEveryLanguage)
{
    const auto languages = shippedLanguages();
    ASSERT_EQ(languages.count("en"), 1u);
    ASSERT_EQ(languages.count("ru"), 1u);

    // Every code the platform can report has an entry.
    for (const std::string_view code : R::all())
    {
        EXPECT_NE(Refusals::find(code), nullptr) << "no phrases for the code " << code;
    }
    EXPECT_EQ(Refusals::catalogue().size(), R::all().size());

    for (const Refusals::Entry &e : Refusals::catalogue())
    {
        for (const std::string_view key : {e.title, e.body, e.doKey})
        {
            if (key.empty())
            {
                continue;
            }
            for (const char *code : {"en", "ru"})
            {
                EXPECT_FALSE(textOf(languages.at(code), key).empty())
                    << e.code << ": " << key << " missing in " << code;
            }
            // The pseudo-language is derived from English: it exists when English does.
            EXPECT_FALSE(Lang::pseudo(textOf(languages.at("en"), key)).empty()) << e.code << ": " << key << " (pseudo)";
        }
        EXPECT_FALSE(e.doKey.empty()) << e.code << " has no what-to-do sentence";
    }
}

TEST_F(RefusalsTest, ARepeatIsNotShownAgain)
{
    EXPECT_EQ(Refusals::show(R::NoTray), Refusals::Show::First);
    EXPECT_EQ(Refusals::show(R::NoTray), Refusals::Show::AlreadyShown);
    // Another code is its own refusal.
    EXPECT_EQ(Refusals::show(R::ShortcutTaken), Refusals::Show::First);
    EXPECT_EQ(Refusals::show("not-a-code"), Refusals::Show::Unknown);
}

TEST_F(RefusalsTest, NoXWaylandHasAPhraseInEveryLanguage)
{
    // Said before any window exists, through the system's own message box:
    // the one refusal no interface test can see, so it is checked here.
    const auto languages = shippedLanguages();
    const Refusals::Entry *e = Refusals::find(R::NoXWayland);
    ASSERT_NE(e, nullptr);
    EXPECT_EQ(e->surface, Refusals::Surface::StartupPrompt);
    for (const auto &[code, lang] : languages)
    {
        EXPECT_FALSE(textOf(lang, e->title).empty()) << code;
        EXPECT_FALSE(textOf(lang, e->body).empty()) << code;
        EXPECT_FALSE(textOf(lang, e->doKey).empty()) << code;
    }
}

// Spec 032 T015 (closes spec 026 T070): every refusal said by notification
// comes out in English, Russian and the pseudo-language with its title, what
// is wrong and what to do; a second report of it says nothing.
TEST_F(RefusalsTest, EachRefusalSaysWhatToDo)
{
    // The shipped files, loaded the way a test may also pick the
    // pseudo-language (ui_text.cc allows it for test files).
    Text::useFilesForTests(std::vector<Lang::EmbeddedLanguageFile>(
        Lang::kEmbeddedLanguageFiles, Lang::kEmbeddedLanguageFiles + Lang::kEmbeddedLanguageFileCount));
    for (const std::string_view language : {"en", "ru", "pseudo"})
    {
        Text::initFrom(language == "pseudo" ? "en" : language, {}, /*showDrafts=*/true);
        if (language == "pseudo")
        {
            ASSERT_TRUE(Text::setLanguage("pseudo"));
        }
        ASSERT_EQ(Text::currentCode(), language);
        for (const Refusals::Entry &e : Refusals::catalogue())
        {
            if (e.surface != Refusals::Surface::TrayBalloon)
            {
                continue;
            }
            Refusals::resetForTests();
            const std::string reason = Kaiwa::Platform::Refusal::withCode(e.code, "the desktop said no");
            const auto said = Refusals::messageFor("Hotkeys", reason, "kaiwa_app --capture");
            ASSERT_TRUE(said.has_value()) << language << ": " << e.code;
            EXPECT_FALSE(said->title.empty()) << language << ": " << e.code;
            // What to do is in the body, with its values filled in.
            const std::string todo =
                Text::fill(e.doKey, {{"reason", "the desktop said no"}, {"command", "kaiwa_app --capture"}});
            EXPECT_NE(said->body.find(todo), std::string::npos) << language << ": " << e.code << ": " << said->body;
            EXPECT_EQ(said->body.find('{'), std::string::npos) << "an unfilled placeholder: " << said->body;
            // Said once per run.
            EXPECT_FALSE(Refusals::messageFor("Hotkeys", reason, "kaiwa_app --capture").has_value()) << e.code;
        }
        // The startup refusal, said before any window, every time.
        const auto startup = Refusals::startupMessage(Kaiwa::Platform::Refusal::NoXWayland);
        ASSERT_TRUE(startup.has_value()) << language;
        EXPECT_FALSE(startup->title.empty());
        EXPECT_NE(startup->body.find(Text::tr("refusal.no_xwayland.do")), std::string::npos) << startup->body;
    }
    Text::resetForTests();
}

// The portal's older reasons carry no code: a Hotkeys refusal still reads
// as the shortcuts refused, and an unknown code is not said here.
TEST_F(RefusalsTest, AnUncodedShortcutRefusalIsStillSaid)
{
    Text::initFrom("en", {}, false);
    const auto said = Refusals::messageFor("Hotkeys", "the desktop refused the shortcuts", "kaiwa_app --capture");
    ASSERT_TRUE(said.has_value());
    EXPECT_NE(said->body.find("the desktop refused the shortcuts"), std::string::npos) << said->body;
    EXPECT_FALSE(Refusals::messageFor("Tray", "no-tray: no watcher", "").has_value()) << "the menu window says that";
    EXPECT_FALSE(Refusals::messageFor("Capture", "something else entirely", "").has_value());
}
