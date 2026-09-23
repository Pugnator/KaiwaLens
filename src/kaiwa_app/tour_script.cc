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
    Chapter chapter{ChapterId::Reading, "Reading on screen", true, {}};
    auto &steps = chapter.steps;

    steps.push_back(step("reading.welcome", "Welcome to KaiwaLens",
                         "KaiwaLens reads the Japanese on your screen - a web page, a game, a video - and tells you "
                         "what it says. This tour shows you how, on a practice page.\n\n"
                         "While the tour is on, only the lit part of the screen responds."));

    Step practice = step("reading.practice", "Your practice page",
                         "Somewhere to try everything without having to find Japanese first. Close it whenever you "
                         "like once the tour is over.");
    practice.anchor = Anchor::PracticePage;
    practice.waiting = "Opening your practice page...";
    steps.push_back(practice);

    Step shortcut = step("reading.shortcut", "Start reading",
                         "Press {key:hotkeys.capture}.\n\nThat shortcut works from anywhere: whatever you are "
                         "reading, it starts KaiwaLens reading the screen.");
    shortcut.anchor = Anchor::PracticePage;
    shortcut.waiting = "Opening your practice page...";
    shortcut.completes = Event::CaptureStarted;
    steps.push_back(shortcut);

    // The capture view is the focus here (research R7): its caption is
    // shown alone while the view is up, and the waiting caption says how
    // to bring it back if the learner closed it.
    Step draw = step("reading.draw", "Draw a box",
                     "Drag a box around the Japanese on the practice page. KaiwaLens reads whatever is inside it.");
    draw.anchor = Anchor::PracticePage;
    draw.waiting = "Press {key:hotkeys.capture}, then drag a box around the Japanese on the practice page.";
    draw.completes = Event::WordsRecognised;
    draw.capture = true;
    steps.push_back(draw);

    Step words = step("reading.words", "The words it found",
                      "These are the words KaiwaLens found, laid over the text itself. Point at one.");
    words.anchor = Anchor::OcrPopups;
    words.waiting = "The words appear over the text. If they have gone, press {key:hotkeys.capture} and draw the "
                    "box again.";
    words.completes = Event::WordLookedUp;
    steps.push_back(words);

    Step card = step("reading.card", "The word's card",
                     "Its reading, what it means, and more. Point at another word to see its card instead; press "
                     "Esc to close it.");
    card.anchor = Anchor::CardWindow;
    card.waiting = "The card opens a moment after you point at a word.";
    steps.push_back(card);

    steps.push_back(step("reading.done", "That is the heart of it",
                         "Press {key:hotkeys.capture}, draw a box, point at a word - on anything you are reading.\n\n"
                         "There is more whenever you want it: the card in detail, following a video, and the rest. "
                         "Open it again from Show me around in Settings."));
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
