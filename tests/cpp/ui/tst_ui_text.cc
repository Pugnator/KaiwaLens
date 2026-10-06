/**
 * @file tst_ui_text.cc
 * @brief The interface text lookup (spec 024): what a screen gets back for a
 *        key, in which language, and when a language may be offered at all.
 *
 * Most cases run against small languages built here, so they test the
 * lookup rather than whatever the shipped files say today. One case loads
 * the files actually compiled in and holds them to the rules the build
 * check enforces, so a broken file fails here too, not only in CI.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "lang_catalog.hh"
#include "ui_text.hh"

#include <ctime>
#include <map>
#include <string>
#include <vector>

using namespace KaiwaUI;

namespace
{
// UTF-8 as \x escapes (constitution, Line endings), the text beside each.
const std::string kRusskiy = "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9";                  // Русский
const std::string kSohranit = "\xD0\xA1\xD0\xBE\xD1\x85\xD1\x80\xD0\xB0\xD0\xBD\xD0\xB8\xD1\x82\xD1\x8C"; // Сохранить
const std::string kPoisk = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA";                                    // поиск
const std::string kPoiska = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA\xD0\xB0";                           // поиска
const std::string kPoiskov = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA\xD0\xBE\xD0\xB2";                  // поисков

// The file texts must outlive the catalogue that points at them.
const std::string kEnHeaders = "language = English\nplural = en\n";
const std::string kEnCommon = "common.list_separator = ,\\s\ncommon.save = Save\ncommon.cancel = Cancel\n"
                              "common.lookups[one] = Looked up once, since {date}.\n"
                              "common.lookups[other] = Looked up {count} times since {date}.\n";
const std::string kRuHeaders = "language = " + kRusskiy + "\nplural = ru\n";
const std::string kRuCommon = "reviewed = Tester, 2026-09-23\n"
                              "# en: ,\\s\ncommon.list_separator = ,\\s\n"
                              "# en: Save\ncommon.save = " +
                              kSohranit +
                              "\n"
                              "# en: Looked up once, since {date}. | Looked up {count} times since {date}.\n"
                              "common.lookups[one] = {count} " +
                              kPoisk +
                              " {date}\n"
                              "common.lookups[few] = {count} " +
                              kPoiska +
                              " {date}\n"
                              "common.lookups[many] = {count} " +
                              kPoiskov + " {date}\n";

Lang::EmbeddedLanguageFile file(const char *code, const char *area, const std::string &text)
{
    return {code, area, text.data(), text.size()};
}

/// English plus a Russian that lacks common.cancel: a draft.
void useDraftRussian(bool showDrafts, std::string_view setting = "")
{
    Text::useFilesForTests({file("en", "_language", kEnHeaders), file("en", "common", kEnCommon),
                            file("ru", "_language", kRuHeaders), file("ru", "common", kRuCommon)});
    Text::initFrom(setting, {}, showDrafts);
}

/// The same Russian, completed: released.
const std::string kRuCommonComplete = kRuCommon + "# en: Cancel\ncommon.cancel = Otmena\n";
void useReleasedRussian(std::string_view setting = "", const std::vector<std::string> &windows = {})
{
    Text::useFilesForTests({file("en", "_language", kEnHeaders), file("en", "common", kEnCommon),
                            file("ru", "_language", kRuHeaders), file("ru", "common", kRuCommonComplete)});
    Text::initFrom(setting, windows, false);
}

bool offered(std::string_view code)
{
    for (const auto &info : Text::available())
    {
        if (info.code == code)
        {
            return true;
        }
    }
    return false;
}
} // namespace

/// Every test here swaps the languages; the next test file must find the
/// real ones again.
class UiText : public ::testing::Test
{
  protected:
    void TearDown() override
    {
        Text::resetForTests();
    }
};

// ──────────────────────────────────────────────────────────────────────
// The files actually compiled in obey the rules the build check enforces.
// ──────────────────────────────────────────────────────────────────────
TEST_F(UiText, TheShippedFilesParseCleanAndEnglishIsReleased)
{
    std::vector<Lang::EmbeddedLanguageFile> shipped(Lang::kEmbeddedLanguageFiles,
                                                    Lang::kEmbeddedLanguageFiles + Lang::kEmbeddedLanguageFileCount);
    ASSERT_FALSE(shipped.empty());

    std::map<std::string, Lang::Language> languages;
    for (const auto &f : shipped)
    {
        Lang::Language &lang = languages[f.code];
        lang.code = f.code;
        if (std::string_view(f.area) == "_language")
        {
            Lang::parseInto(lang, f.area, std::string_view(f.data, f.size));
        }
    }
    for (const auto &f : shipped)
    {
        if (std::string_view(f.area) != "_language")
        {
            Lang::parseInto(languages[f.code], f.area, std::string_view(f.data, f.size));
        }
    }
    ASSERT_EQ(languages.count("en"), 1u) << "English, the source language, is not compiled in";
    for (const auto &[code, lang] : languages)
    {
        EXPECT_FALSE(lang.name.empty()) << code << ": no 'language =' header";
        EXPECT_TRUE(lang.hasRule) << code << ": no 'plural =' header";
        for (const auto &d : lang.diagnostics)
        {
            ADD_FAILURE() << d.file << ".lang:" << d.line << ": " << d.message;
        }
    }
    EXPECT_TRUE(Lang::status(languages.at("en"), languages.at("en")).released);
    EXPECT_FALSE(languages.at("en").neverTerms.empty()) << "English has no terms table";
}

// ──────────────────────────────────────────────────────────────────────
// The shipped Russian (spec 024 US2): its counts, and the gate.
// ──────────────────────────────────────────────────────────────────────
TEST_F(UiText, TheShippedRussianCountsTheRussianWay)
{
    Text::initFrom("ru", {}, true);
    ASSERT_EQ(Text::currentCode(), "ru");
    const std::string raz = "\xD1\x80\xD0\xB0\xD0\xB7 ";          // "раз "
    const std::string raza = "\xD1\x80\xD0\xB0\xD0\xB7\xD0\xB0 "; // "раза "
    const auto lookups = [](int32_t n) { return Text::plural("card.lookups", n, {{"date", "D"}}); };
    for (int32_t n : {1, 21})
    {
        EXPECT_NE(lookups(n).find(std::to_string(n) + " " + raz), std::string::npos) << lookups(n);
    }
    for (int32_t n : {3, 22})
    {
        EXPECT_NE(lookups(n).find(std::to_string(n) + " " + raza), std::string::npos) << lookups(n);
    }
    for (int32_t n : {5, 11, 12})
    {
        EXPECT_NE(lookups(n).find(std::to_string(n) + " " + raz), std::string::npos) << lookups(n);
    }
    // A second noun, a second set of endings: черта, черты, черт.
    EXPECT_EQ(Text::plural("card.kanji.strokes", 1), "1 \xD1\x87\xD0\xB5\xD1\x80\xD1\x82\xD0\xB0");
    EXPECT_EQ(Text::plural("card.kanji.strokes", 22), "22 \xD1\x87\xD0\xB5\xD1\x80\xD1\x82\xD1\x8B");
    EXPECT_EQ(Text::plural("card.kanji.strokes", 11), "11 \xD1\x87\xD0\xB5\xD1\x80\xD1\x82");
    EXPECT_NE(std::string(Text::tr("common.error")), "Error") << "Russian fell back to English";
}

TEST_F(UiText, TheShippedRussianIsOfferedOnlyOnceReviewed)
{
    Text::initFrom("", {"ru-RU"}, true);
    const Text::LanguageInfo *ru = nullptr;
    const auto listed = Text::available();
    for (const auto &info : listed)
    {
        ru = info.code == "ru" ? &info : ru;
    }
    ASSERT_NE(ru, nullptr) << "Russian is not compiled in";
    if (!ru->draft)
    {
        // Reviewed and complete: released, so Windows' language picks it.
        Text::initFrom("", {"ru-RU"}, false);
        EXPECT_EQ(Text::currentCode(), "ru");
        return;
    }
    EXPECT_EQ(Text::currentCode(), "en") << "a draft is never chosen from Windows' language";
    Text::initFrom("", {"ru-RU"}, false);
    EXPECT_FALSE(offered("ru")) << "a draft is offered while drafts are hidden";
    EXPECT_EQ(Text::currentCode(), "en");
    Text::initFrom("ru", {"ru-RU"}, false);
    EXPECT_EQ(Text::currentCode(), "en") << "a hidden draft named in the setting was used";
}

// ──────────────────────────────────────────────────────────────────────
// Lookup, labels and the fallback chain.
// ──────────────────────────────────────────────────────────────────────
TEST_F(UiText, LabelsKeepTheirIdentityWhateverTheText)
{
    useReleasedRussian();
    EXPECT_STREQ(Text::label("common.save"), "Save###common.save");
    EXPECT_STREQ(Text::label("common.save", "KaiwaLensSettings"), "Save###KaiwaLensSettings");
    ASSERT_TRUE(Text::setLanguage("ru"));
    EXPECT_EQ(std::string(Text::label("common.save")), kSohranit + "###common.save");
}

TEST_F(UiText, AMissingPhraseShowsEnglishThenTheKey)
{
    useDraftRussian(true);
    ASSERT_TRUE(Text::setLanguage("ru"));
    EXPECT_STREQ(Text::tr("common.cancel"), "Cancel");
    EXPECT_STREQ(Text::tr("common.no_such_key"), "common.no_such_key");
}

TEST_F(UiText, SwitchingBumpsTheGenerationAndRefreshesLabels)
{
    useReleasedRussian();
    const std::string before = Text::label("common.save");
    const auto generation = Text::generation();
    ASSERT_TRUE(Text::setLanguage("ru"));
    EXPECT_GT(Text::generation(), generation);
    EXPECT_NE(std::string(Text::label("common.save")), before);
    EXPECT_FALSE(Text::setLanguage("xx"));
    EXPECT_EQ(Text::currentCode(), "ru");
}

TEST_F(UiText, PluralPicksTheFormByTheLanguagesOwnRule)
{
    useReleasedRussian("ru");
    ASSERT_EQ(Text::currentCode(), "ru");
    EXPECT_EQ(Text::plural("common.lookups", 1, {{"date", "D"}}), "1 " + kPoisk + " D");
    EXPECT_EQ(Text::plural("common.lookups", 21, {{"date", "D"}}), "21 " + kPoisk + " D");
    EXPECT_EQ(Text::plural("common.lookups", 3, {{"date", "D"}}), "3 " + kPoiska + " D");
    EXPECT_EQ(Text::plural("common.lookups", 22, {{"date", "D"}}), "22 " + kPoiska + " D");
    EXPECT_EQ(Text::plural("common.lookups", 5, {{"date", "D"}}), "5 " + kPoiskov + " D");
    EXPECT_EQ(Text::plural("common.lookups", 11, {{"date", "D"}}), "11 " + kPoiskov + " D");
    ASSERT_TRUE(Text::setLanguage("en"));
    EXPECT_EQ(Text::plural("common.lookups", 1, {{"date", "D"}}), "Looked up once, since D.");
    EXPECT_EQ(Text::plural("common.lookups", 2, {{"date", "D"}}), "Looked up 2 times since D.");
}

TEST_F(UiText, FillNeverReadsATranslationAsAFormat)
{
    // Static: file() keeps a pointer to the text, and a temporary here was
    // freed before the phrases were read - Windows' heap happened to leave
    // it intact, Linux's reused it (spec 026).
    static const std::string kOdd = "common.odd = 100% {unknown} {name} %s %n\n";
    Text::useFilesForTests({file("en", "_language", kEnHeaders), file("en", "common", kOdd)});
    Text::initFrom("", {}, false);
    EXPECT_EQ(Text::fill("common.odd", {{"name", "X"}}), "100% {unknown} X %s %n");
}

// ──────────────────────────────────────────────────────────────────────
// Numbers, lists and dates follow the interface language.
// ──────────────────────────────────────────────────────────────────────
TEST_F(UiText, NumbersFollowTheLanguage)
{
    useReleasedRussian();
    EXPECT_EQ(Text::number(1234567), "1,234,567");
    EXPECT_EQ(Text::number(1.5, 1), "1.5");
    ASSERT_TRUE(Text::setLanguage("ru"));
    EXPECT_NE(Text::number(1234567), "1,234,567");
    EXPECT_EQ(Text::number(1.5, 1), "1,5");
    EXPECT_EQ(Text::number(12), "12");
}

TEST_F(UiText, ListsUseTheSeparatorPhrase)
{
    useReleasedRussian();
    EXPECT_EQ(Text::list({"JMdict", "Tatoeba", "KANJIDIC"}), "JMdict, Tatoeba, KANJIDIC");
    EXPECT_EQ(Text::list({}), "");
}

TEST_F(UiText, DatesFollowTheLanguage)
{
    useReleasedRussian();
    const std::time_t when = 1790157600; // 2026-09-23
    const std::string en = Text::shortDate(when);
    ASSERT_TRUE(Text::setLanguage("ru"));
    const std::string ru = Text::shortDate(when);
    EXPECT_FALSE(en.empty());
    EXPECT_NE(en, ru);
    EXPECT_NE(ru.find('\xD1'), std::string::npos) << "no Cyrillic in the Russian date: " << ru;
}

TEST_F(UiText, WideRoundTripsCyrillicAndJapanese)
{
    const std::wstring w = Text::wide(kRusskiy + " \xE3\x81\x82"); // Русский あ
    ASSERT_EQ(w.size(), 9u);
    EXPECT_EQ(w[0], L'\x0420');
    EXPECT_EQ(w[8], L'\x3042');
}

// ──────────────────────────────────────────────────────────────────────
// The gate (FR-027): a draft is never offered unless drafts are shown, and
// never chosen from Windows even when they are.
// ──────────────────────────────────────────────────────────────────────
TEST_F(UiText, ADraftIsHiddenAndNeverChosenFromWindows)
{
    useDraftRussian(false);
    EXPECT_FALSE(offered("ru"));
    EXPECT_FALSE(Text::setLanguage("ru"));

    Text::initFrom("", {"ru-RU", "en-US"}, false);
    EXPECT_EQ(Text::currentCode(), "en");
    Text::initFrom("ru", {"ru-RU"}, false);
    EXPECT_EQ(Text::currentCode(), "en") << "a hidden draft named in the setting must not be used";
}

TEST_F(UiText, AShownDraftCanBeChosenButNotFromWindows)
{
    useDraftRussian(true);
    EXPECT_TRUE(offered("ru"));
    Text::initFrom("", {"ru-RU"}, true);
    EXPECT_EQ(Text::currentCode(), "en");
    Text::initFrom("ru", {}, true);
    EXPECT_EQ(Text::currentCode(), "ru");
    bool marked = false;
    for (const auto &info : Text::available())
    {
        marked = marked || (info.code == "ru" && info.draft && info.statusSummary.find("missing") != std::string::npos);
    }
    EXPECT_TRUE(marked) << "a draft must be listed as a draft, with the reason";
}

TEST_F(UiText, AReleasedLanguageFollowsWindowsAndTheSettingWins)
{
    useReleasedRussian("", {"ru-RU", "en-US"});
    EXPECT_EQ(Text::currentCode(), "ru");
    useReleasedRussian("en", {"ru-RU"});
    EXPECT_EQ(Text::currentCode(), "en");
    useReleasedRussian("xx", {"ru-RU"});
    EXPECT_EQ(Text::currentCode(), "ru");
}

TEST_F(UiText, AutomaticFollowsWindowsButNeverToADraft)
{
    // Settings' "Automatic (Windows)" (T051): the choice a start with
    // ui.language empty would make, applied now.
    useReleasedRussian("en");
    ASSERT_EQ(Text::currentCode(), "en");
    const auto generation = Text::generation();
    EXPECT_EQ(Text::followWindows({"ru-RU", "en-US"}), "ru");
    EXPECT_EQ(Text::currentCode(), "ru");
    EXPECT_GT(Text::generation(), generation);
    EXPECT_EQ(Text::followWindows({"de-DE"}), "en") << "a language that is not shipped gives English";

    useDraftRussian(true, "ru");
    ASSERT_EQ(Text::currentCode(), "ru");
    EXPECT_EQ(Text::followWindows({"ru-RU"}), "en") << "Windows never picks a draft, even a shown one";
}

TEST_F(UiText, ThePseudoLanguageIsGeneratedFromEnglish)
{
    useDraftRussian(true);
    ASSERT_TRUE(Text::setLanguage("pseudo"));
    const std::string save = Text::tr("common.save");
    EXPECT_EQ(save.front(), '[');
    EXPECT_EQ(save.back(), ']');
    EXPECT_EQ(save.find("Save"), std::string::npos);
    const std::string lookups = Text::plural("common.lookups", 3, {{"date", "D"}});
    EXPECT_NE(lookups.find("3"), std::string::npos) << lookups;
    EXPECT_NE(lookups.find("D"), std::string::npos) << lookups;
    EXPECT_NE(std::string(Text::label("common.save")).find("###common.save"), std::string::npos);
}
