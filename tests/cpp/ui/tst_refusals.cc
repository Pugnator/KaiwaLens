/**
 * @file tst_refusals.cc
 * @brief Every refusal the platform can report is said in every language,
 *        with what to do, and only once per run (spec 032 T003,
 *        contracts/refusal-codes.md).
 *
 * The phrases are checked in the language files actually compiled in, so a
 * key renamed or dropped from a file fails here, not on a learner's desktop.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/session.hh"
#include "lang_catalog.hh"
#include "lang_table.hh"
#include "refusals.hh"

#include <map>
#include <string>

using namespace KaiwaUI;
namespace R = Kaiwa::Platform::Refusal;

namespace
{
/// The shipped languages, parsed as the program parses them.
std::map<std::string, Lang::Language> shippedLanguages()
{
    std::map<std::string, Lang::Language> languages;
    const auto *files = Lang::kEmbeddedLanguageFiles;
    for (int pass = 0; pass < 2; ++pass)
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
