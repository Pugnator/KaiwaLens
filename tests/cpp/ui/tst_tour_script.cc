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

#include "tour_script.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <cctype>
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
