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
Step act(std::string id, Event event, std::string detail, std::string demo, std::string scene)
{
    Step step;
    step.caption = "tour." + id + ".caption";
    step.id = std::move(id);
    step.completes = event;
    step.settingKey = std::move(detail);
    step.demo = std::move(demo);
    step.scene = std::move(scene);
    return step;
}

/// A step that only shows something, completed by Next.
Step show(std::string id, std::string scene)
{
    Step step;
    step.caption = "tour." + id + ".caption";
    step.id = std::move(id);
    step.scene = std::move(scene);
    return step;
}

Chapter reading()
{
    Chapter chapter{ChapterId::Reading, "tour.chapter.reading", true, {}};
    chapter.steps.push_back(show("reading.welcome", "page"));
    chapter.steps.push_back(act("reading.shortcut", Event::ShortcutPressed, "capture", "reading.shortcut", "page"));
    chapter.steps.push_back(act("reading.draw", Event::BoxOverText, {}, "reading.draw", "page.armed"));
    chapter.steps.push_back(act("reading.words", Event::WordPointed, {}, "reading.words", "page.popups"));
    chapter.steps.push_back(show("reading.card", "page.card:nihon"));
    chapter.steps.push_back(show("reading.done", "page"));
    return chapter;
}
} // namespace

std::vector<Chapter> pretendScript()
{
    return {reading()};
}

} // namespace Tour
