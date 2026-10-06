/**
 * @file tst_tour_model.cc
 * @brief The tour's step machine (spec 023, spec 031): where the learner is,
 *        what moves them on, and what the record says happened.
 *
 * The rule these tests guard above all is the old tour's best one: a step
 * that waits for a real action moves on because the action happened, not
 * because something else did. And the new one's: every step shown leaves a
 * record of what the learner actually did there (FR-023).
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "tour_model.hh"

#include <string>
#include <vector>

using namespace Tour;

namespace
{
Clock::time_point at(int32_t seconds)
{
    // 2026-09-23T10:00:00Z plus @p seconds: a fixed instant, so records
    // format the same on every machine and every run.
    return Clock::time_point{} + std::chrono::seconds(1790157600 + seconds);
}

Step waitFor(std::string id, Event event)
{
    Step step;
    step.id = std::move(id);
    step.completes = event;
    return step;
}

Step showOnly(std::string id)
{
    Step step;
    step.id = std::move(id);
    return step;
}

/// welcome (show only) -> capture -> words -> look up.
std::vector<Chapter> script()
{
    Chapter reading{ChapterId::Reading, "Reading on screen", true, {}};
    reading.steps.push_back(showOnly("reading.welcome"));
    reading.steps.push_back(waitFor("reading.capture", Event::ShortcutPressed));
    reading.steps.push_back(waitFor("reading.words", Event::BoxOverText));
    reading.steps.push_back(waitFor("reading.lookup", Event::WordPointed));

    Chapter card{ChapterId::Card, "The word card", false, {}};
    card.steps.push_back(waitFor("card.pitch", Event::PitchPointed));
    Step theme = waitFor("card.theme", Event::SearchTyped);
    theme.settingKey = "ui.theme";
    card.steps.push_back(theme);
    return {reading, card};
}

std::string currentId(const Model &model)
{
    const Step *step = model.current();
    return step == nullptr ? "(none)" : step->id;
}
} // namespace

// ──────────────────────────────────────────────────────────────────────
// The real action, and only the real action, moves a waiting step on.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, TheCompletingEventAdvancesAndOthersDoNot)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    ASSERT_TRUE(model.next(at(2))); // welcome is show-only
    ASSERT_EQ(currentId(model), "reading.capture");

    EXPECT_FALSE(model.event(Event::WordPointed, {}, at(3))) << "pointing at a word is not the shortcut";
    EXPECT_EQ(currentId(model), "reading.capture");

    EXPECT_TRUE(model.event(Event::ShortcutPressed, {}, at(5)));
    EXPECT_EQ(currentId(model), "reading.words");
}

// ──────────────────────────────────────────────────────────────────────
// Next is for steps with nothing to do. A step waiting for an action is
// passed with Skip, so the record cannot claim the learner did something
// they did not.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, NextDoesNotCompleteAStepThatWaitsForAnAction)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.next(at(1));
    EXPECT_FALSE(model.next(at(2)));
    EXPECT_EQ(currentId(model), "reading.capture");
}

// ──────────────────────────────────────────────────────────────────────
// Every step shown leaves one record: what happened, how long it took.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, EveryOutcomeIsRecordedWithItsDuration)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.next(at(2));                             // welcome: Next after 2 s
    model.skip(at(7));                             // capture: skipped after 5 s
    model.autoSkip("nothing to recognise", at(7)); // words: auto-skipped at once
    model.leave(at(19));                           // look up: left after 12 s

    const auto records = model.takeRecords();
    ASSERT_EQ(records.size(), 4u);
    EXPECT_EQ(records[0].outcome, Outcome::CompletedNext) << "Next is recorded apart from an action (spec 031)";
    EXPECT_DOUBLE_EQ(records[0].seconds, 2.0);
    EXPECT_EQ(records[1].outcome, Outcome::Skipped);
    EXPECT_DOUBLE_EQ(records[1].seconds, 5.0);
    EXPECT_EQ(records[2].outcome, Outcome::AutoSkipped);
    EXPECT_EQ(records[2].reason, "nothing to recognise");
    EXPECT_EQ(records[3].outcome, Outcome::Left);
    EXPECT_DOUBLE_EQ(records[3].seconds, 12.0);
    EXPECT_EQ(records[3].step, "reading.lookup");

    EXPECT_TRUE(model.takeRecords().empty()) << "records are handed over once";
}

// ──────────────────────────────────────────────────────────────────────
// Leaving keeps the place; starting again resumes there (FR-015).
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, LeaveKeepsThePlaceAndStartResumesThere)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.next(at(1));
    model.event(Event::ShortcutPressed, {}, at(2));
    ASSERT_EQ(currentId(model), "reading.words");

    model.leave(at(3));
    EXPECT_EQ(model.current(), nullptr) << "leaving ends the tour at once";
    EXPECT_EQ(model.states().at(ChapterId::Reading), (ChapterState{ChapterStatus::InProgress, 2}));

    Model later(script(), model.states()); // a restart: state from settings
    later.start(ChapterId::Reading, at(100));
    EXPECT_EQ(currentId(later), "reading.words");
}

// ──────────────────────────────────────────────────────────────────────
// The last step done finishes the chapter; a replay touches only it.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, FinishingAChapterAndReplayingIt)
{
    Model model(script(), {{ChapterId::Card, {ChapterStatus::InProgress, 1}}});
    model.start(ChapterId::Reading, at(0));
    model.next(at(1));
    model.event(Event::ShortcutPressed, {}, at(2));
    model.event(Event::BoxOverText, {}, at(3));
    model.event(Event::WordPointed, {}, at(4));
    EXPECT_EQ(model.current(), nullptr);
    EXPECT_EQ(model.states().at(ChapterId::Reading).status, ChapterStatus::Done);

    model.start(ChapterId::Reading, at(10)); // replay
    EXPECT_EQ(currentId(model), "reading.welcome") << "a finished chapter replays from the start";
    EXPECT_EQ(model.states().at(ChapterId::Card), (ChapterState{ChapterStatus::InProgress, 1}))
        << "replaying one chapter must not reset another";
}

// ──────────────────────────────────────────────────────────────────────
// A setting step completes on ITS setting, not on any change.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, AStepWaitsForTheDetailItNames)
{
    Model model(script(), {});
    model.start(ChapterId::Card, at(0));
    model.event(Event::PitchPointed, {}, at(1));
    ASSERT_EQ(currentId(model), "card.theme");

    EXPECT_FALSE(model.event(Event::SearchTyped, "hotkeys.capture", at(2)));
    EXPECT_TRUE(model.event(Event::SearchTyped, "ui.theme", at(3)));
}

// ──────────────────────────────────────────────────────────────────────
// A saved step the script no longer has starts the chapter over rather
// than pointing past its end.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, AStaleSavedStepStartsTheChapterOver)
{
    Model model(script(), {{ChapterId::Reading, {ChapterStatus::InProgress, 40}}});
    model.start(ChapterId::Reading, at(0));
    EXPECT_EQ(currentId(model), "reading.welcome");
}

// ──────────────────────────────────────────────────────────────────────
// Persistence round-trips, and damage costs a replay, never a crash.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, StatesRoundTripThroughTheirSettingsText)
{
    const ChapterState states[] = {
        {ChapterStatus::NotStarted, 0},
        {ChapterStatus::InProgress, 3},
        {ChapterStatus::Done, 0},
        {ChapterStatus::Skipped, 0},
    };
    for (const auto &state : states)
    {
        EXPECT_EQ(stateFromString(stateToString(state)), state) << stateToString(state);
    }
    EXPECT_EQ(stateFromString("in_progress:-2").status, ChapterStatus::NotStarted);
    EXPECT_EQ(stateFromString("in_progress:x").status, ChapterStatus::NotStarted);
    EXPECT_EQ(stateFromString("").status, ChapterStatus::NotStarted);
}

// ──────────────────────────────────────────────────────────────────────
// Who gets the tour started for them (FR-017, FR-018).
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, OnlyANewcomerGetsTheTourStartedForThem)
{
    EXPECT_TRUE(shouldAutoStart({}, false)) << "a fresh install";
    EXPECT_FALSE(shouldAutoStart({}, true)) << "finished the old tour: offered, never forced";
    EXPECT_FALSE(shouldAutoStart({{ChapterId::Reading, {ChapterStatus::InProgress, 2}}}, false))
        << "part-way through: offered a resume, not restarted";
    EXPECT_FALSE(shouldAutoStart({{ChapterId::Reading, {ChapterStatus::Done, 0}}}, false));
}

// ──────────────────────────────────────────────────────────────────────
// The record line: one per step, tab-separated, a reason that cannot break
// the columns.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, RecordLinesAreOneLineOfFixedColumns)
{
    StepRecord record;
    record.at = at(0);
    record.chapter = "card";
    record.step = "card.kanji";
    record.outcome = Outcome::AutoSkipped;
    record.seconds = 0.04;
    record.reason = "word has\tno kanji\n";

    EXPECT_EQ(formatRecord(record),
              "2026-09-23T10:00:00Z\tcard\tcard.kanji\tauto_skipped\t0.0\tword has no kanji \t-\t0");
}

// ──────────────────────────────────────────────────────────────────────
// Spec 031: the record says whether the demonstration was watched or
// interrupted, and how often it was shown again (contracts/tour-record.md).
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, TheRecordHasDemoAndReplays)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.demoWatched();
    model.next(at(2));
    model.replayed();
    model.demoWatched();
    model.event(Event::ShortcutPressed, {}, at(9));

    const auto records = model.takeRecords();
    ASSERT_EQ(records.size(), 2u);
    EXPECT_EQ(records[0].demo, DemoSeen::Watched);
    EXPECT_EQ(records[1].demo, DemoSeen::Watched);
    EXPECT_EQ(records[1].replays, 1);
    EXPECT_EQ(formatRecord(records[1]), "2026-09-23T10:00:09Z\treading\treading.capture\tcompleted\t7.0\t\twatched\t1");
}

TEST(TourModel, ReplaysAreCounted)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.replayed();
    model.replayed();
    model.replayed();
    model.next(at(1));
    model.skip(at(2)); // the next step starts from nothing
    const auto records = model.takeRecords();
    ASSERT_EQ(records.size(), 2u);
    EXPECT_EQ(records[0].replays, 3);
    EXPECT_EQ(records[1].replays, 0);
    EXPECT_EQ(records[1].demo, DemoSeen::None);
}

TEST(TourModel, AnInterruptedDemonstrationIsRecorded)
{
    Model model(script(), {});
    model.start(ChapterId::Reading, at(0));
    model.next(at(1));
    model.demoInterrupted();
    model.demoWatched(); // a later replay played to its end: the learner still acted during one
    model.event(Event::ShortcutPressed, {}, at(4));
    const auto records = model.takeRecords();
    ASSERT_EQ(records.size(), 2u);
    EXPECT_EQ(records[1].demo, DemoSeen::Interrupted);
}

TEST(TourModel, ASixColumnLineStillReads)
{
    const auto old = parseRecord("2026-09-23T10:00:00Z\tcard\tcard.kanji\tauto_skipped\t0.0\tword has no kanji");
    ASSERT_TRUE(old.has_value());
    EXPECT_EQ(old->chapter, "card");
    EXPECT_EQ(old->outcome, Outcome::AutoSkipped);
    EXPECT_EQ(old->reason, "word has no kanji");
    EXPECT_EQ(old->demo, DemoSeen::None);
    EXPECT_EQ(old->replays, 0);

    StepRecord written;
    written.at = at(65);
    written.chapter = "reading";
    written.step = "reading.draw";
    written.outcome = Outcome::CompletedNext;
    written.seconds = 13.9;
    written.demo = DemoSeen::Interrupted;
    written.replays = 2;
    const auto back = parseRecord(formatRecord(written));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->at, written.at);
    EXPECT_EQ(back->outcome, Outcome::CompletedNext);
    EXPECT_DOUBLE_EQ(back->seconds, 13.9);
    EXPECT_EQ(back->demo, DemoSeen::Interrupted);
    EXPECT_EQ(back->replays, 2);

    EXPECT_FALSE(parseRecord("not a record").has_value());
    EXPECT_FALSE(parseRecord("2026-09-23T10:00:00Z\tcard\tcard.kanji\tnonsense\t0.0\t").has_value());
}

// ──────────────────────────────────────────────────────────────────────
// Spec 031: a pretend-screen step waits for its own detail - the capture
// shortcut is not the Watch shortcut.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, APretendStepWaitsForItsOwnDetail)
{
    Chapter reading{ChapterId::Reading, "tour.reading.title", true, {}};
    Step shortcut = waitFor("reading.shortcut", Event::ShortcutPressed);
    shortcut.settingKey = "capture";
    reading.steps.push_back(shortcut);
    reading.steps.push_back(waitFor("reading.draw", Event::BoxOverText));
    Model model({reading}, {});
    model.start(ChapterId::Reading, at(0));
    EXPECT_FALSE(model.event(Event::ShortcutPressed, "watch", at(1)));
    EXPECT_FALSE(model.event(Event::BoxMissedText, {}, at(1)));
    EXPECT_TRUE(model.event(Event::ShortcutPressed, "capture", at(2)));
    EXPECT_FALSE(model.event(Event::BoxMissedText, {}, at(3))) << "a box that misses the text does not complete it";
    EXPECT_TRUE(model.event(Event::BoxOverText, {}, at(4)));
}

// ──────────────────────────────────────────────────────────────────────
// Shortcuts are named as bound (FR-007); a typo shows rather than vanishes.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, ShortcutPlaceholdersAreFilledFromTheSettings)
{
    const auto lookup = [](const std::string &key) -> std::string
    { return key == "hotkeys.capture" ? "Ctrl+Shift+J" : ""; };

    EXPECT_EQ(substituteKeys("Press {key:hotkeys.capture} now.", lookup), "Press Ctrl+Shift+J now.");
    EXPECT_EQ(substituteKeys("Press {key:hotkeys.nope}.", lookup), "Press {key:hotkeys.nope}.");
    EXPECT_EQ(substituteKeys("No placeholder.", lookup), "No placeholder.");
}

// ──────────────────────────────────────────────────────────────────────
// Spec 031 T038: the resume offer's other answer starts the chapter over.
// ──────────────────────────────────────────────────────────────────────
TEST(TourModel, StartingOverBeginsAtTheFirstStep)
{
    Model model(script(), {{ChapterId::Reading, {ChapterStatus::InProgress, 2}}});
    model.start(ChapterId::Reading, at(0));
    ASSERT_EQ(model.stepIndex(), 2) << "it resumes first";
    model.startOver(at(1));
    EXPECT_EQ(model.stepIndex(), 0);
    EXPECT_EQ(model.states().at(ChapterId::Reading), (ChapterState{ChapterStatus::InProgress, 0}));
    EXPECT_TRUE(model.takeRecords().empty()) << "starting over is not an outcome of the step";
}
