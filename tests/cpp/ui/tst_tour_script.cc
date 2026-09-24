/**
 * @file tst_tour_script.cc
 * @brief Every word the focus tour shows is checked before a learner sees it
 *        (spec 023).
 *
 * The script is data, and data is where a tour quietly breaks: a step that
 * names an anchor nobody reports waits for ever; a placeholder with a typo
 * prints `{key:hotkeys.captrue}` at the learner; a caption that says "OCR"
 * speaks the codebase's language, not theirs (FR-021, constitution IV).
 */

#include <gtest/gtest.h>

#include "lang_catalog.hpp"
#include "lang_table.hpp"
#include "tour_script.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <regex>
#include <set>
#include <string>

using namespace Tour;

namespace
{
std::string lower(std::string text)
{
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

/// Every piece of text a step can put on screen, in English: the step
/// holds phrase keys (spec 024), and these checks are about the words.
std::vector<std::string> textsOf(const Step &step)
{
    std::vector<std::string> texts;
    for (const std::string *key : {&step.title, &step.caption, &step.waiting})
    {
        if (!key->empty())
        {
            texts.emplace_back(KaiwaUI::Text::tr(*key));
        }
    }
    texts.push_back(step.autoSkipReason);
    return texts;
}

/// Does @p text contain @p word as a whole word (so "tokens" and
/// "broken" are told apart from "token")?
bool containsWord(const std::string &text, const std::string &word)
{
    const std::string haystack = lower(text);
    for (std::size_t at = haystack.find(word); at != std::string::npos; at = haystack.find(word, at + 1))
    {
        const bool startOk = at == 0 || !std::isalpha(static_cast<unsigned char>(haystack[at - 1]));
        const std::size_t end = at + word.size();
        const bool endOk = end >= haystack.size() || !std::isalpha(static_cast<unsigned char>(haystack[end]));
        if (startOk && endOk)
        {
            return true;
        }
    }
    return false;
}

/// Lower case for ASCII and for Russian's capitals (А-Я, Ё), in UTF-8.
std::string foldCase(const std::string &text)
{
    std::string out = lower(text);
    for (std::size_t i = 0; i + 1 < out.size(); ++i)
    {
        auto *b = reinterpret_cast<unsigned char *>(&out[i]);
        if (b[0] == 0xD0 && b[1] >= 0x90 && b[1] <= 0x9F)
        {
            b[1] += 0x20; // А-П -> а-п
        }
        else if (b[0] == 0xD0 && b[1] >= 0xA0 && b[1] <= 0xAF)
        {
            b[0] = 0xD1; // Р-Я -> р-я
            b[1] -= 0x20;
        }
        else if (b[0] == 0xD0 && b[1] == 0x81)
        {
            b[0] = 0xD1; // Ё -> ё
            b[1] = 0x91;
        }
    }
    return out;
}

/// Does @p text use @p term as a whole word, in any script? Every byte of
/// a multi-byte character counts as part of a word, so "корпуса" is a
/// different word from "корпус" - as "tokens" is from "token".
bool usesTerm(const std::string &text, const std::string &term)
{
    const auto wordByte = [](char c)
    {
        const auto u = static_cast<unsigned char>(c);
        return u >= 0x80 || std::isalnum(u) != 0;
    };
    // Placeholders are names the code fills, not words anyone reads:
    // {index} is not the word "index" (as in tools/check_lang.py).
    static const std::regex placeholder(R"(\{([a-z_]+|key:[a-z0-9_.]+)\})");
    const std::string haystack = foldCase(std::regex_replace(text, placeholder, " "));
    const std::string needle = foldCase(term);
    for (std::size_t at = haystack.find(needle); at != std::string::npos; at = haystack.find(needle, at + 1))
    {
        const std::size_t end = at + needle.size();
        if ((at == 0 || !wordByte(haystack[at - 1])) && (end >= haystack.size() || !wordByte(haystack[end])))
        {
            return true;
        }
    }
    return false;
}

/// Every language compiled in, parsed as the app parses it: the headers
/// first, so a plural form is read under its own language's rule.
std::map<std::string, KaiwaUI::Lang::Language> shippedLanguages()
{
    namespace Lang = KaiwaUI::Lang;
    std::map<std::string, Lang::Language> languages;
    for (const bool headers : {true, false})
    {
        for (std::size_t i = 0; i < Lang::kEmbeddedLanguageFileCount; ++i)
        {
            const auto &f = Lang::kEmbeddedLanguageFiles[i];
            if ((std::string_view(f.area) == "_language") == headers)
            {
                languages[f.code].code = f.code;
                Lang::parseInto(languages[f.code], f.area, std::string_view(f.data, f.size));
            }
        }
    }
    return languages;
}
} // namespace

// ──────────────────────────────────────────────────────────────────────
// Every word the tour shows is a phrase English has (spec 024): a key
// with no phrase would put the key itself on the learner's screen.
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, EveryTextIsAPhraseEnglishHas)
{
    for (const auto &chapter : script())
    {
        EXPECT_TRUE(KaiwaUI::Text::has(chapter.title)) << chapter.title;
        for (const auto &step : chapter.steps)
        {
            for (const std::string *key : {&step.title, &step.caption, &step.waiting})
            {
                if (!key->empty())
                {
                    EXPECT_TRUE(KaiwaUI::Text::has(*key)) << step.id << ": no English phrase " << *key;
                }
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// The codebase's words never reach the screen (FR-021).
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, NoCaptionSpeaksTheCodebasesLanguage)
{
    const char *banned[] = {"ocr", "snippet", "corpus", "token", "tokens", "anchor", "mode"};
    for (const auto &chapter : script())
    {
        for (const auto &step : chapter.steps)
        {
            for (const auto &text : textsOf(step))
            {
                for (const char *word : banned)
                {
                    EXPECT_FALSE(containsWord(text, word)) << step.id << " says '" << word << "': " << text;
                }
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// ...in every language: each translation has its own words for these, in
// its terms table's "never" column (spec 024 FR-022).
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, NoTranslationUsesItsLanguagesNeverTerms)
{
    const auto languages = shippedLanguages();
    ASSERT_GE(languages.size(), 1u);
    for (const auto &[code, lang] : languages)
    {
        EXPECT_FALSE(lang.neverTerms.empty()) << code << " has no terms table";
        for (const auto &[key, phrase] : lang.phrases)
        {
            if (phrase.area != "tour" && phrase.area != "practice")
            {
                continue;
            }
            std::vector<std::string> values{phrase.text};
            for (const auto &form : phrase.forms)
            {
                values.push_back(form.second);
            }
            for (const auto &value : values)
            {
                for (const auto &term : lang.neverTerms)
                {
                    EXPECT_FALSE(usesTerm(value, term)) << code << "/" << key << " says '" << term << "': " << value;
                }
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// A step can only light something a surface actually reports.
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, EveryAnchorIsOneASurfaceReports)
{
    const auto &known = knownAnchors();
    for (const auto &chapter : script())
    {
        for (const auto &step : chapter.steps)
        {
            if (!step.anchor.empty())
            {
                EXPECT_NE(std::find(known.begin(), known.end(), step.anchor), known.end())
                    << step.id << " lights an anchor nobody reports: " << step.anchor;
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// Every shortcut placeholder names a real setting (FR-007).
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, EveryShortcutPlaceholderNamesARealSetting)
{
    std::set<std::string> settings;
    for (const auto &key : knownKeys())
    {
        settings.insert(std::string(key.setting));
    }
    for (const auto &chapter : script())
    {
        for (const auto &step : chapter.steps)
        {
            for (const auto &text : textsOf(step))
            {
                // Substituting with a lookup that knows only the real keys
                // must leave no placeholder behind.
                const auto filled = substituteKeys(text, [&settings](const std::string &key)
                                                   { return settings.count(key) ? "X" : ""; });
                EXPECT_EQ(filled.find("{key:"), std::string::npos) << step.id << ": " << text;
            }
        }
    }
}

// ──────────────────────────────────────────────────────────────────────
// The script's own shape.
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, StepsAreWellFormed)
{
    std::set<std::string> ids;
    bool sawRequired = false;
    for (const auto &chapter : script())
    {
        sawRequired = sawRequired || (chapter.id == ChapterId::Reading && chapter.required);
        const std::string prefix = std::string(chapterKey(chapter.id)) + ".";
        EXPECT_FALSE(chapter.steps.empty()) << chapterKey(chapter.id);
        for (const auto &step : chapter.steps)
        {
            EXPECT_TRUE(ids.insert(step.id).second) << "duplicate step id " << step.id;
            EXPECT_EQ(step.id.rfind(prefix, 0), 0u) << step.id << " is not under " << prefix;
            EXPECT_FALSE(step.title.empty()) << step.id;
            EXPECT_FALSE(step.caption.empty()) << step.id;
            // A step that lights something must say what to expect while
            // that thing is not on screen yet, or it shows nothing useful.
            if (!step.anchor.empty())
            {
                EXPECT_FALSE(step.waiting.empty())
                    << step.id << " lights " << step.anchor << " but has no waiting line";
            }
            if (step.capture)
            {
                EXPECT_TRUE(step.completes.has_value()) << step.id << ": a capture step waits for the capture";
            }
        }
    }
    EXPECT_TRUE(sawRequired) << "the reading chapter must exist and be the required one (FR-009)";
}

// ──────────────────────────────────────────────────────────────────────
// The core path does the real thing at each point that has one (FR-006):
// start a capture, get words back, point at one.
// ──────────────────────────────────────────────────────────────────────
TEST(TourScript, TheReadingChapterWaitsForTheRealActions)
{
    const auto chapters = script();
    const auto &reading = chapters.front();
    ASSERT_EQ(reading.id, ChapterId::Reading);

    std::vector<Event> awaited;
    for (const auto &step : reading.steps)
    {
        if (step.completes)
        {
            awaited.push_back(*step.completes);
        }
    }
    const std::vector<Event> expected = {Event::CaptureStarted, Event::WordsRecognised, Event::WordLookedUp};
    EXPECT_EQ(awaited, expected);
}
