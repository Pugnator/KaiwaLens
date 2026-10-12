/**
 * @file tst_update_rules.cc
 * @brief The updater's decisions that need no network: what a finished
 *        check shows (spec 017 T022), and what an installer's log says about
 *        the last update (T016).
 */
#include "gtest/gtest.h"

#include <update/update_checker.hh>

#include "update_policy.hh"

using Update::CheckOutcome;
using Update::InstallLogVerdict;

// ──────────────────────────────────────────────────────────────────────
// A check at startup speaks only to offer an update; one the user asked
// for always answers.
// ──────────────────────────────────────────────────────────────────────
TEST(UpdateCheckOutcome, AnUpdateIsOfferedWhoeverAsked)
{
    EXPECT_EQ(Update::checkOutcome(false, false, true), CheckOutcome::Prompt);
    EXPECT_EQ(Update::checkOutcome(true, false, true), CheckOutcome::Prompt);
}

TEST(UpdateCheckOutcome, AManualCheckAlwaysAnswers)
{
    EXPECT_EQ(Update::checkOutcome(true, false, false), CheckOutcome::UpToDate);
    EXPECT_EQ(Update::checkOutcome(true, true, false), CheckOutcome::CheckFailed);
}

TEST(UpdateCheckOutcome, AStartupCheckIsSilentUnlessItHasSomethingToOffer)
{
    EXPECT_EQ(Update::checkOutcome(false, false, false), CheckOutcome::Silent);
    EXPECT_EQ(Update::checkOutcome(false, true, false), CheckOutcome::Silent)
        << "a failed check at startup must not greet the user with an error";
}

TEST(UpdateCheckOutcome, AFailedCheckNeverPrompts)
{
    // updateAvailable is false whenever the check failed, but the rule must
    // not depend on the caller keeping that promise.
    EXPECT_EQ(Update::checkOutcome(true, true, true), CheckOutcome::CheckFailed);
    EXPECT_EQ(Update::checkOutcome(false, true, true), CheckOutcome::Silent);
}

// ──────────────────────────────────────────────────────────────────────
// The installer's log. The success line is Inno Setup 6.7's own, taken
// from a real install on the CI runner (windows_installer.yml, 2026-09-28).
// ──────────────────────────────────────────────────────────────────────
namespace
{
constexpr const char *kFinished = "2026-09-28 12:23:18.757   Setup version: Inno Setup version 6.7.1\n"
                                  "2026-09-28 12:23:23.783   Installation process succeeded.\n"
                                  "2026-09-28 12:23:23.783   Need to restart Windows? No\n"
                                  "2026-09-28 12:23:23.798   Deinitializing Setup.\n"
                                  "2026-09-28 12:23:23.814   Log closed.\n";
constexpr const char *kRolledBack = "2026-09-28 12:23:18.757   Setup version: Inno Setup version 6.7.1\n"
                                    "2026-09-28 12:23:21.100   Rolling back changes.\n"
                                    "2026-09-28 12:23:21.500   Deinitializing Setup.\n"
                                    "2026-09-28 12:23:21.510   Log closed.\n";
constexpr const char *kMidway = "2026-09-28 12:23:18.757   Setup version: Inno Setup version 6.7.1\n"
                                "2026-09-28 12:23:20.000   -- File entry --\n";
} // namespace

TEST(InstallLog, AFinishedInstallIsSuccessWhenWrittenOrLater)
{
    EXPECT_EQ(Update::judgeInstallLog(kFinished, false), InstallLogVerdict::Succeeded);
    EXPECT_EQ(Update::judgeInstallLog(kFinished, true), InstallLogVerdict::Succeeded);
}

TEST(InstallLog, AClosedLogWithoutSuccessIsAFailure)
{
    EXPECT_EQ(Update::judgeInstallLog(kRolledBack, false), InstallLogVerdict::Failed);
    EXPECT_EQ(Update::judgeInstallLog(kRolledBack, true), InstallLogVerdict::Failed)
        << "closed is closed, however recent";
}

TEST(InstallLog, AnOpenLogIsNotJudgedWhileItMayStillBeWritten)
{
    // The installer relaunches the app from its [Run] section, possibly
    // before its last lines are out.
    EXPECT_EQ(Update::judgeInstallLog(kMidway, true), InstallLogVerdict::StillWriting);
}

TEST(InstallLog, AnOldOpenLogIsAnInstallerThatDied)
{
    EXPECT_EQ(Update::judgeInstallLog(kMidway, false), InstallLogVerdict::Failed);
    EXPECT_EQ(Update::judgeInstallLog("", false), InstallLogVerdict::Failed);
}

// Spec 032 T005 (FR-013): only Windows checks for a newer KaiwaLens. Linux
// gets new versions from kaiwalens.org (no update route for now, owner,
// 2026-10-01); the Mac developer build is built from the source.
TEST(AppUpdates, OfferedOnlyOnWindows)
{
    using Kaiwa::Platform::System;
    EXPECT_TRUE(KaiwaUI::appUpdatesOfferedOn(System::Windows));
    EXPECT_FALSE(KaiwaUI::appUpdatesOfferedOn(System::Windows, true));
    EXPECT_FALSE(KaiwaUI::appUpdatesOfferedOn(System::Linux));
    EXPECT_FALSE(KaiwaUI::appUpdatesOfferedOn(System::MacOS));
}
