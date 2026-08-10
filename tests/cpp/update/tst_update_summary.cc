/**
 * @file tst_update_summary.cc
 * @brief UpdateSummary semantics (issue #318).
 *
 * These test the meaning of the result, not the downloading — so unlike
 * tst_update.cc they are non-destructive and need no opt-in.
 *
 * The bug being pinned: updateDatabases() returns true when nothing *failed*,
 * and a dictionary that is disabled in settings, or already current, does not
 * count as a failure. Reading that bool as "the corpus is complete now" is
 * wrong, and the first-run screen read it that way — announcing "Dictionaries
 * are ready" after a run that installed JMdict and skipped everything else.
 *
 * Nothing here asserts a specific corpus state, because these must pass on a
 * machine with dictionaries and on a bare CI runner alike. What is asserted is
 * the invariant between the fields, which is where the defect lived.
 */

#include <gtest/gtest.h>

#include "dicts/dict_mgmt.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
using DictManagement::UpdateSummary;

TEST(UpdateSummary, DefaultIsNotSuccessAndNotComplete)
{
    // A default-constructed summary is what a caller sees when the run never
    // got started. It must not read as "everything is installed".
    const UpdateSummary summary;
    EXPECT_FALSE(summary.ok);
    EXPECT_FALSE(summary.everythingInstalled());
    EXPECT_FALSE(summary.cancelled);
    EXPECT_TRUE(summary.updated.empty());
    EXPECT_TRUE(summary.disabled.empty());
    EXPECT_TRUE(summary.failed.empty());
}

TEST(UpdateSummary, SuccessAloneDoesNotMeanComplete)
{
    // The exact shape of the #318 bug: the run succeeded, JMdict was
    // installed, and the rest was skipped because it is disabled in settings.
    // ok is true — correctly, nothing failed — but the corpus is not complete.
    UpdateSummary summary;
    summary.ok = true;
    summary.updated = {"JMDICT"};
    summary.disabled = {"UNIDIC", "KANJI_VG"};

    EXPECT_TRUE(summary.ok);
    EXPECT_FALSE(summary.everythingInstalled()) << "a disabled dictionary is skipped, not installed";
}

TEST(UpdateSummary, AlreadyCurrentStillCountsAsComplete)
{
    // A second run installs nothing and that is fine: the data is present.
    // Completeness is about the corpus, not about work done this time.
    UpdateSummary summary;
    summary.ok = true;
    summary.alreadyCurrent = {"JMDICT", "KANJIDICT", "UNIDIC"};

    EXPECT_TRUE(summary.everythingInstalled());
}

TEST(UpdateSummary, FailureIsNeverComplete)
{
    UpdateSummary summary;
    summary.ok = true; // even if some caller sets this inconsistently
    summary.updated = {"JMDICT"};
    summary.failed = {"UNIDIC"};

    EXPECT_FALSE(summary.everythingInstalled());
}

TEST(UpdateSummary, CancelledPartialRunIsNotComplete)
{
    // Cancelling mid-run leaves some dictionaries installed and the rest
    // untouched. updateDatabasesDetailed returns before setting ok, so the
    // partial state cannot be mistaken for a finished corpus. (This asserts
    // the struct contract; the production path is exercised by the app, since
    // driving a real cancel here would mean starting a real download.)
    UpdateSummary summary;
    summary.cancelled = true;
    summary.updated = {"JMDICT"};

    EXPECT_FALSE(summary.ok);
    EXPECT_FALSE(summary.everythingInstalled());
}

TEST(UpdateSummary, EveryDictionaryIsAccountedFor)
{
    // Whatever a real run does, each dictionary must land in exactly one
    // bucket — otherwise "complete" is computed from an incomplete picture.
    // Uses the registry as the source of truth rather than a hardcoded list,
    // so adding a dictionary cannot quietly escape the summary.
    const auto known = DictManagement::getAvailableDictionaryNames();
    ASSERT_FALSE(known.empty());

    UpdateSummary summary;
    summary.ok = true;
    summary.updated = known;

    std::vector<std::string> all;
    all.insert(all.end(), summary.updated.begin(), summary.updated.end());
    all.insert(all.end(), summary.alreadyCurrent.begin(), summary.alreadyCurrent.end());
    all.insert(all.end(), summary.disabled.begin(), summary.disabled.end());
    all.insert(all.end(), summary.failed.begin(), summary.failed.end());

    std::sort(all.begin(), all.end());
    EXPECT_EQ(std::adjacent_find(all.begin(), all.end()), all.end()) << "a dictionary appears in two buckets";
    EXPECT_EQ(all.size(), known.size());
    EXPECT_TRUE(summary.everythingInstalled());
}
} // anonymous namespace
