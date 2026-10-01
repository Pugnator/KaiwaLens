/**
 * @file tour_chapters.cc
 * @brief The tour's chapters on the pretend screen (spec 031). See the header.
 */

#include "tour_chapters.hh"

#include <utility>

namespace Tour
{

namespace
{
/// A step the learner completes by doing @p event (with @p detail, when it
/// names one) on the pretend screen, after @p demo shows how.
Step act(std::string id, std::string caption, Event event, std::string detail, std::string demo, std::string scene)
{
    Step step;
    step.caption = std::move(caption);
    step.id = std::move(id);
    step.completes = event;
    step.settingKey = std::move(detail);
    step.demo = std::move(demo);
    step.scene = std::move(scene);
    return step;
}

/// A step that only shows something, completed by Next.
Step show(std::string id, std::string caption, std::string scene)
{
    Step step;
    step.caption = std::move(caption);
    step.id = std::move(id);
    step.scene = std::move(scene);
    return step;
}

Chapter reading()
{
    Chapter chapter{ChapterId::Reading, "tour.chapter.reading", true, {}};
    chapter.steps.push_back(show("reading.welcome", "tour.reading.welcome.caption", "page"));
    chapter.steps.push_back(act("reading.shortcut", "tour.reading.shortcut.caption", Event::ShortcutPressed, "capture",
                                "reading.shortcut", "page"));
    chapter.steps.push_back(
        act("reading.draw", "tour.reading.draw.caption", Event::BoxOverText, {}, "reading.draw", "page.armed"));
    chapter.steps.push_back(
        act("reading.words", "tour.reading.words.caption", Event::WordPointed, {}, "reading.words", "page.popups"));
    chapter.steps.push_back(show("reading.card", "tour.reading.card.caption", "page.card:nihon"));
    chapter.steps.push_back(show("reading.done", "tour.reading.done.caption", "page"));
    return chapter;
}
Chapter card()
{
    Chapter chapter{ChapterId::Card, "tour.chapter.card", false, {}};
    chapter.steps.push_back(show("card.meanings", "tour.card.meanings.caption", "page.card:nihon"));
    chapter.steps.push_back(
        act("card.pitch", "tour.card.pitch.caption", Event::PitchPointed, {}, "card.pitch", "page.card:nihon"));
    chapter.steps.push_back(
        act("card.kanji", "tour.card.kanji.caption", Event::KanjiPageOpened, {}, "card.kanji", "page.card:nihon"));
    chapter.steps.push_back(act("card.strokes", "tour.card.strokes.caption", Event::StrokesPointed, {}, "card.strokes",
                                "page.card:nihon.kanji"));
    chapter.steps.push_back(act("card.examples", "tour.card.examples.caption", Event::ExamplesOpened, {},
                                "card.examples", "page.card:nihon"));
    // No sound: speech is a system service the tour must not need (FR-002).
    chapter.steps.push_back(
        act("card.hear", "tour.card.hear.caption", Event::HearItClicked, {}, "card.hear", "page.card:nihon"));
    chapter.steps.push_back(show("card.size", "tour.card.size.caption", "page.card:nihon"));
    return chapter;
}
Chapter watch()
{
    Chapter chapter{ChapterId::Watch, "tour.chapter.watch", false, {}};
    chapter.steps.push_back(act("watch.shortcut", "tour.watch.shortcut.caption", Event::ShortcutPressed, "watch",
                                "watch.shortcut", "video"));
    chapter.steps.push_back(
        act("watch.box", "tour.watch.box.caption", Event::SubtitleBoxDrawn, {}, "watch.box", "video.armed"));
    // Completed by the pretend video itself: the second subtitle the line
    // has followed. Nothing for the learner to do but watch.
    chapter.steps.push_back(
        act("watch.follows", "tour.watch.follows.caption", Event::SubtitleAdvanced, "2", {}, "video.following"));
    chapter.steps.push_back(
        act("watch.point", "tour.watch.point.caption", Event::WordPointed, {}, "watch.point", "video.following"));
    return chapter;
}
Chapter everything()
{
    Chapter chapter{ChapterId::Everything, "tour.chapter.everything", false, {}};
    chapter.steps.push_back(act("everything.tray", "tour.everything.tray.caption", Event::TrayIconClicked, {},
                                "everything.tray", "desktop"));
    // Completed when the pretend search finds something (tour_window.cc).
    chapter.steps.push_back(act("everything.search", "tour.everything.search.caption", Event::SearchTyped, "found",
                                "everything.search", "desktop.search"));
    chapter.steps.push_back(act("everything.settings", "tour.everything.settings.caption", Event::SettingsOpened, {},
                                "everything.settings", "desktop.menu"));
    chapter.steps.push_back(act("everything.theme", "tour.everything.theme.caption", Event::SettingsThemeSwitched, {},
                                "everything.theme", "desktop.settings"));
    chapter.steps.push_back(show("everything.shortcuts", "tour.everything.shortcuts.caption", "desktop.settings"));
    return chapter;
}
} // namespace

std::vector<Chapter> pretendScript()
{
    return {reading(), card(), watch(), everything()};
}

} // namespace Tour
