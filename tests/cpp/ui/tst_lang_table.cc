/**
 * @file tst_lang_table.cc
 * @brief Interface languages as data (spec 024): the file format, plural
 *        rules, placeholders, the pseudo-language, the fallback chain, the
 *        release gate and the choice of language.
 *
 * The cases under "the file format" are the shared cases of
 * specs/024-ui-localization/contracts/lang-file.md. tools/check_lang.py's
 * self-test runs the same ones, so the build check and the program cannot
 * disagree about what a file means without one of them failing.
 */

#include <gtest/gtest.h>

#include "lang_table.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

using namespace KaiwaUI::Lang;

namespace
{
// UTF-8 as \x escapes (constitution, Line endings), the text beside each.
const std::string kPrivet = "\xD0\x9F\xD1\x80\xD0\xB8\xD0\xB2\xD0\xB5\xD1\x82";          // Привет
const std::string kRusskiy = "\xD0\xA0\xD1\x83\xD1\x81\xD1\x81\xD0\xBA\xD0\xB8\xD0\xB9"; // Русский
const std::string kPoisk = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA";                   // поиск
const std::string kPoiska = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA\xD0\xB0";          // поиска
const std::string kPoiskov = "\xD0\xBF\xD0\xBE\xD0\xB8\xD1\x81\xD0\xBA\xD0\xBE\xD0\xB2"; // поисков

Language english()
{
    Language en;
    en.code = "en";
    parseInto(en, "_language", "language = English\nplural = en\n");
    parseInto(en, "a", "a.hello = Hello\na.count[one] = {count} thing\na.count[other] = {count} things\n");
    parseInto(en, "b", "b.bye = Bye\n");
    return en;
}

/// A complete, reviewed, current Russian for english(): released.
Language releasedRussian()
{
    Language ru;
    ru.code = "ru";
    parseInto(ru, "_language", "language = " + kRusskiy + "\nplural = ru\n");
    parseInto(ru, "a",
              "reviewed = Tester, 2026-09-23\n"
              "# en: Hello\n"
              "a.hello = " +
                  kPrivet +
                  "\n"
                  "# en: {count} thing | {count} things\n"
                  "a.count[one] = {count} " +
                  kPoisk +
                  "\n"
                  "a.count[few] = {count} " +
                  kPoiska +
                  "\n"
                  "a.count[many] = {count} " +
                  kPoiskov + "\n");
    parseInto(ru, "b", "reviewed = Tester, 2026-09-23\n# en: Bye\nb.bye = Poka\n");
    return ru;
}

Language one(std::string_view area, std::string_view text)
{
    Language lang;
    lang.code = "en";
    parseInto(lang, area, text);
    return lang;
}

bool has(const std::vector<std::string> &v, const std::string &s)
{
    return std::find(v.begin(), v.end(), s) != v.end();
}
} // namespace

// ──────────────────────────────────────────────────────────────────────
// The file format: contracts/lang-file.md's shared cases.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, PlainEntriesReadAndTrim)
{
    const Language lang = one("a", "a.b = Hello   \n");
    ASSERT_EQ(lang.phrases.count("a.b"), 1u);
    EXPECT_EQ(lang.phrases.at("a.b").text, "Hello");
    EXPECT_TRUE(lang.diagnostics.empty());
}

TEST(LangTable, EscapesAreTheOnlyOnesDocumented)
{
    const Language lang =
        one("a", "a.lead = \\sHello\na.lines = one\\ntwo\na.slash = back\\\\slash\na.other = keep\\q\n");
    EXPECT_EQ(lang.phrases.at("a.lead").text, " Hello");
    EXPECT_EQ(lang.phrases.at("a.lines").text, "one\ntwo");
    EXPECT_EQ(lang.phrases.at("a.slash").text, "back\\slash");
    EXPECT_EQ(lang.phrases.at("a.other").text, "keep\\q");
}

TEST(LangTable, HashInsideAValueIsText)
{
    EXPECT_EQ(one("a", "a.b = x # not a comment\n").phrases.at("a.b").text, "x # not a comment");
}

TEST(LangTable, CrlfBomAndTheIncbinNulAreAccepted)
{
    const Language lang = one("_language", std::string("\xEF\xBB\xBF"
                                                       "language = X\r\nplural = en\r\n") +
                                               '\0');
    EXPECT_EQ(lang.name, "X");
    EXPECT_TRUE(lang.hasRule);
    EXPECT_TRUE(lang.diagnostics.empty());
}

TEST(LangTable, MalformedKeysAreDiagnosed)
{
    EXPECT_FALSE(one("a", "A.b = x\n").diagnostics.empty());
    EXPECT_FALSE(one("ab", "ab = x\n").diagnostics.empty());
    EXPECT_FALSE(one("a", "just some words\n").diagnostics.empty());
}

TEST(LangTable, AKeyOutsideItsAreaIsDiagnosed)
{
    const Language lang = one("a", "x.b = Hello\n");
    ASSERT_EQ(lang.diagnostics.size(), 1u);
    EXPECT_NE(lang.diagnostics[0].message.find("area"), std::string::npos);
}

TEST(LangTable, DuplicatesAreDiagnosedAndTheLaterWins)
{
    Language lang;
    lang.code = "en";
    parseInto(lang, "a", "a.b = first\n");
    parseInto(lang, "a", "a.b = second\n");
    EXPECT_EQ(lang.phrases.at("a.b").text, "second");
    EXPECT_EQ(lang.diagnostics.size(), 1u);
}

TEST(LangTable, PlainAndPluralTogetherIsDiagnosed)
{
    EXPECT_FALSE(one("a", "a.b = x\na.b[one] = y\n").diagnostics.empty());
}

TEST(LangTable, AFormTheRuleDoesNotUseIsDiagnosed)
{
    Language lang;
    lang.code = "en";
    parseInto(lang, "_language", "language = English\nplural = en\n");
    parseInto(lang, "a", "a.b[few] = x\n");
    EXPECT_FALSE(lang.diagnostics.empty());
}

TEST(LangTable, AnUnknownRuleIsDiagnosedAndEnglishIsUsed)
{
    const Language lang = one("_language", "language = X\nplural = klingon\n");
    EXPECT_FALSE(lang.diagnostics.empty());
    EXPECT_EQ(lang.rule, PluralRule::En);
}

TEST(LangTable, ReviewMarksAreReadPerArea)
{
    const Language lang = one("a", "reviewed = Tester, 2026-09-23\na.b = x\n");
    ASSERT_EQ(lang.reviewed.count("a"), 1u);
    EXPECT_EQ(lang.reviewed.at("a"), "Tester, 2026-09-23");
    EXPECT_FALSE(one("a", "reviewed = \n").diagnostics.empty());
}

TEST(LangTable, SourceLinesAttachToTheNextEntry)
{
    const Language lang = one("a", "# en: Hello\na.b = " + kPrivet + "\na.c = no source\n");
    EXPECT_TRUE(lang.phrases.at("a.b").hasSource);
    EXPECT_EQ(lang.phrases.at("a.b").source, "Hello");
    EXPECT_FALSE(lang.phrases.at("a.c").hasSource);
}

TEST(LangTable, TheTermsTableIsRead)
{
    const Language lang = one("_language", "language = X\nplural = en\n# == Terms ==\n# concept | use | never\n"
                                           "# the box | word boxes | Popup, snippet\n# == End terms ==\n");
    EXPECT_TRUE(has(lang.neverTerms, "popup"));
    EXPECT_TRUE(has(lang.neverTerms, "snippet"));
    EXPECT_FALSE(has(lang.neverTerms, "never"));
}

// ──────────────────────────────────────────────────────────────────────
// Plural rules: CLDR's integer rules for the shipped languages.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, EnglishPluralIsOneOrOther)
{
    EXPECT_EQ(category(PluralRule::En, 1), PluralCategory::One);
    for (long long n : {0LL, 2LL, 5LL, 11LL, 21LL, 101LL})
    {
        EXPECT_EQ(category(PluralRule::En, n), PluralCategory::Other) << n;
    }
}

TEST(LangTable, RussianPluralFollowsCldr)
{
    for (long long n : {1LL, 21LL, 101LL, 1001LL})
    {
        EXPECT_EQ(category(PluralRule::Ru, n), PluralCategory::One) << n;
    }
    for (long long n : {2LL, 4LL, 22LL, 24LL, 102LL})
    {
        EXPECT_EQ(category(PluralRule::Ru, n), PluralCategory::Few) << n;
    }
    for (long long n : {0LL, 5LL, 11LL, 12LL, 14LL, 25LL, 111LL, 112LL})
    {
        EXPECT_EQ(category(PluralRule::Ru, n), PluralCategory::Many) << n;
    }
    EXPECT_EQ(category(PluralRule::Ru, -3), PluralCategory::Few);
}

// ──────────────────────────────────────────────────────────────────────
// Placeholders: filled by name, everything else left exactly as written.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, FillReplacesNamedPlaceholdersInAnyOrder)
{
    EXPECT_EQ(fill("{b} then {a}, {a} again", {{"a", "1"}, {"b", "2"}}), "2 then 1, 1 again");
}

TEST(LangTable, FillLeavesEverythingElseAsWritten)
{
    EXPECT_EQ(fill("50% of {count}", {{"count", "3"}}), "50% of 3");
    EXPECT_EQ(fill("{nope} {Big} {unclosed", {{"count", "3"}}), "{nope} {Big} {unclosed");
    EXPECT_EQ(fill("Press {key:hotkeys.capture}", {{"key", "x"}}), "Press {key:hotkeys.capture}");
    EXPECT_EQ(fill("%s %d %n", {}), "%s %d %n");
}

TEST(LangTable, PlaceholdersAreListedOnce)
{
    const auto names = placeholdersOf("{a} {b} {a} {Big} {key:hotkeys.capture} {x");
    ASSERT_EQ(names.size(), 3u);
    EXPECT_EQ(names[0], "a");
    EXPECT_EQ(names[1], "b");
    EXPECT_EQ(names[2], "key:hotkeys.capture");
}

// ──────────────────────────────────────────────────────────────────────
// The pseudo-language: bracketed, accented, longer, placeholders intact.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, PseudoBracketsAccentsAndLengthens)
{
    const std::string english = "Settings saved";
    const std::string p = pseudo(english);
    ASSERT_GE(p.size(), 2u);
    EXPECT_EQ(p.front(), '[');
    EXPECT_EQ(p.back(), ']');
    // No plain ASCII letter survives outside a placeholder.
    EXPECT_EQ(std::count_if(p.begin(), p.end(), [](unsigned char c) { return std::isalpha(c) != 0; }), 0) << p;
    // Measured in characters, not bytes: accented letters are two bytes.
    std::size_t chars = 0;
    for (const char raw : p)
    {
        const auto c = static_cast<unsigned char>(raw);
        chars += (c & 0xC0) != 0x80 ? 1 : 0;
    }
    EXPECT_GE(chars * 10, english.size() * 14) << p;
}

TEST(LangTable, PseudoKeepsPlaceholdersAndLineBreaks)
{
    const std::string p = pseudo("Found {count} words\nin {key:hotkeys.capture}");
    EXPECT_NE(p.find("{count}"), std::string::npos) << p;
    EXPECT_NE(p.find("{key:hotkeys.capture}"), std::string::npos) << p;
    EXPECT_NE(p.find('\n'), std::string::npos) << p;
}

// ──────────────────────────────────────────────────────────────────────
// The fallback chain and the "# en:" source lines.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, ResolveFallsBackToEnglishThenToNothing)
{
    const Language en = english();
    Language ru = releasedRussian();
    ru.phrases.erase("b.bye");
    EXPECT_EQ(resolve(&ru, en, "a.hello")->text, kPrivet);
    EXPECT_EQ(resolve(&ru, en, "b.bye")->text, "Bye");
    EXPECT_EQ(resolve(&ru, en, "c.none"), nullptr);
    EXPECT_EQ(resolve(nullptr, en, "a.hello")->text, "Hello");
}

TEST(LangTable, SourceOfJoinsPluralFormsInOrder)
{
    const Language en = english();
    EXPECT_EQ(sourceOf(en.phrases.at("a.hello")), "Hello");
    EXPECT_EQ(sourceOf(en.phrases.at("a.count")), "{count} thing | {count} things");
    EXPECT_EQ(sourceOf(one("a", "a.b = one\\ntwo\n").phrases.at("a.b")), "one\\ntwo");
}

// ──────────────────────────────────────────────────────────────────────
// The gate (research R19): released only when nothing is left to do.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, EnglishIsReleased)
{
    const Language en = english();
    EXPECT_TRUE(status(en, en).released);
}

TEST(LangTable, ACompleteReviewedCurrentTranslationIsReleased)
{
    const Status s = status(releasedRussian(), english());
    EXPECT_TRUE(s.released) << s.summary();
    EXPECT_EQ(s.summary(), "released");
}

TEST(LangTable, AMissingKeyMakesADraft)
{
    Language ru = releasedRussian();
    ru.phrases.erase("b.bye");
    const Status s = status(ru, english());
    EXPECT_FALSE(s.released);
    EXPECT_TRUE(has(s.missing, "b.bye"));
    EXPECT_NE(s.summary().find("1 missing"), std::string::npos) << s.summary();
}

TEST(LangTable, ChangedEnglishMakesTheTranslationStale)
{
    Language en = english();
    parseInto(en, "a", "a.hello = Hello!\n"); // the English moved on (a duplicate, which is fine here)
    const Status s = status(releasedRussian(), en);
    EXPECT_FALSE(s.released);
    EXPECT_TRUE(has(s.stale, "a.hello"));
}

TEST(LangTable, ATranslationWithNoSourceLineIsStale)
{
    Language ru = releasedRussian();
    ru.phrases.at("b.bye").hasSource = false;
    EXPECT_TRUE(has(status(ru, english()).stale, "b.bye"));
}

TEST(LangTable, AnUnreviewedAreaMakesADraft)
{
    Language ru = releasedRussian();
    ru.reviewed.erase("b");
    const Status s = status(ru, english());
    EXPECT_FALSE(s.released);
    EXPECT_TRUE(has(s.unreviewedAreas, "b"));
}

TEST(LangTable, AMissingAreaMakesADraft)
{
    Language en = english();
    parseInto(en, "c", "c.new = New\n");
    const Status s = status(releasedRussian(), en);
    EXPECT_FALSE(s.released);
    EXPECT_TRUE(has(s.missingAreas, "c"));
}

TEST(LangTable, ADiagnosticMakesADraft)
{
    Language ru = releasedRussian();
    parseInto(ru, "a", "this line is broken\n");
    EXPECT_FALSE(status(ru, english()).released);
}

TEST(LangTable, AnIncompletePluralIsMissing)
{
    Language ru = releasedRussian();
    ru.phrases.at("a.count").forms.erase(PluralCategory::Few);
    EXPECT_TRUE(has(status(ru, english()).missing, "a.count"));
}

// ──────────────────────────────────────────────────────────────────────
// Choosing: the learner's setting, then Windows' DISPLAY language among
// released languages, then English.
// ──────────────────────────────────────────────────────────────────────
TEST(LangTable, TheSettingWinsWhenOffered)
{
    const Choice c = choose("ru", {"en-US"}, {"en", "ru"}, {"en"});
    EXPECT_EQ(c.code, "ru");
    EXPECT_EQ(c.reason, ChoiceReason::Chosen);
}

TEST(LangTable, AHiddenDraftInTheSettingFallsThroughWithANote)
{
    const Choice c = choose("ru", {"en-US"}, {"en"}, {"en"});
    EXPECT_EQ(c.code, "en");
    EXPECT_FALSE(c.note.empty());
}

TEST(LangTable, WindowsDisplayLanguagePicksAReleasedLanguage)
{
    const Choice c = choose("", {"ru-RU", "en-US"}, {"en", "ru"}, {"en", "ru"});
    EXPECT_EQ(c.code, "ru");
    EXPECT_EQ(c.reason, ChoiceReason::Windows);
}

TEST(LangTable, WindowsNeverPicksADraftEvenWhenShown)
{
    EXPECT_EQ(choose("", {"ru-RU"}, {"en", "ru"}, {"en"}).code, "en");
}

TEST(LangTable, AnUnshippedWindowsLanguageGivesEnglish)
{
    const Choice c = choose("", {"de-DE"}, {"en", "ru"}, {"en", "ru"});
    EXPECT_EQ(c.code, "en");
    EXPECT_EQ(c.reason, ChoiceReason::Default);
}

TEST(LangTable, TheSecondWindowsLanguageIsTriedToo)
{
    EXPECT_EQ(choose("", {"de-DE", "ru-RU"}, {"en", "ru"}, {"en", "ru"}).code, "ru");
}
