/**
 * @file tour_script.cc
 * @brief What the focus tour says (spec 023). See the header.
 *
 * Writing rules for every caption here (docs/UI-WRITING.md, FR-021):
 * the thing is called what the screen calls it; no "OCR", "snippet",
 * "corpus" or "token" (tst_tour_script.cc checks); one instruction per
 * step; a waiting caption says what will appear and what to do if it
 * does not.
 */

#include "tour_script.hpp"

#include "ui_text.hpp"

namespace Tour
{

namespace
{
Step step(std::string id, std::string title, std::string caption)
{
    Step s;
    s.id = std::move(id);
    s.title = std::move(title);
    s.caption = std::move(caption);
    return s;
}

Chapter reading()
{
    // Every string is a phrase key; the words are in lang/<code>/tour.lang
    // (spec 024), and tst_tour_script.cc holds each language's words to the
    // writing rules above.
    namespace ui = KaiwaUI::Text;
    Chapter chapter{ChapterId::Reading, ui::key("tour.chapter.reading"), true, {}};
    auto &steps = chapter.steps;

    steps.push_back(
        step("reading.welcome", ui::key("tour.reading.welcome.title"), ui::key("tour.reading.welcome.body")));

    Step practice =
        step("reading.practice", ui::key("tour.reading.practice.title"), ui::key("tour.reading.practice.body"));
    practice.anchor = Anchor::PracticePage;
    practice.waiting = ui::key("tour.reading.practice.waiting");
    steps.push_back(practice);

    Step shortcut =
        step("reading.shortcut", ui::key("tour.reading.shortcut.title"), ui::key("tour.reading.shortcut.body"));
    shortcut.anchor = Anchor::PracticePage;
    shortcut.waiting = ui::key("tour.reading.practice.waiting");
    shortcut.completes = Event::CaptureStarted;
    steps.push_back(shortcut);

    // The capture view is the focus here (research R7): its caption is
    // shown alone while the view is up, and the waiting caption says how
    // to bring it back if the learner closed it.
    Step draw = step("reading.draw", ui::key("tour.reading.draw.title"), ui::key("tour.reading.draw.body"));
    draw.anchor = Anchor::PracticePage;
    draw.waiting = ui::key("tour.reading.draw.waiting");
    draw.completes = Event::WordsRecognised;
    draw.capture = true;
    steps.push_back(draw);

    Step words = step("reading.words", ui::key("tour.reading.words.title"), ui::key("tour.reading.words.body"));
    words.anchor = Anchor::OcrPopups;
    words.waiting = ui::key("tour.reading.words.waiting");
    words.completes = Event::WordLookedUp;
    steps.push_back(words);

    Step card = step("reading.card", ui::key("tour.reading.card.title"), ui::key("tour.reading.card.body"));
    card.anchor = Anchor::CardWindow;
    card.waiting = ui::key("tour.reading.card.waiting");
    steps.push_back(card);

    steps.push_back(step("reading.done", ui::key("tour.reading.done.title"), ui::key("tour.reading.done.body")));
    return chapter;
}
} // namespace

const std::vector<std::string_view> &knownAnchors()
{
    static const std::vector<std::string_view> anchors = {
        Anchor::PracticePage,  Anchor::PracticeLine,   Anchor::OcrPopups,        Anchor::CardWindow,
        Anchor::CardMeanings,  Anchor::CardPitch,      Anchor::CardKanjiPage,    Anchor::CardExamplesPage,
        Anchor::CardHearIt,    Anchor::WatchStrip,     Anchor::DictionarySearch, Anchor::SettingsTheme,
        Anchor::SettingsStrip, Anchor::SettingsCorpus, Anchor::SettingsHotkeys,  Anchor::TrayIcon,
    };
    return anchors;
}

const std::vector<KnownKey> &knownKeys()
{
    // The fallbacks are basic_settings.yml's defaults, used only if a
    // settings file has lost the key altogether.
    static const std::vector<KnownKey> keys = {
        {"hotkeys.capture", "Ctrl+Alt+X"}, {"hotkeys.dictionary", "Ctrl+Alt+S"}, {"hotkeys.grammar", "Ctrl+Alt+G"},
        {"hotkeys.watch", "Ctrl+Alt+W"},   {"hotkeys.tour_skip", "Ctrl+Alt+N"},  {"hotkeys.tour_leave", "Ctrl+Alt+Q"},
    };
    return keys;
}

std::vector<Chapter> script()
{
    std::vector<Chapter> chapters;
    chapters.push_back(reading());
    // The card, Watch and everything-else chapters follow as their user
    // stories are built (tasks.md, phases 4-6).
    return chapters;
}

} // namespace Tour
