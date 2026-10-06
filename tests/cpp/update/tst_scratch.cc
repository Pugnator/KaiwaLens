/**
 * @file tst_scratch.cc
 * @brief Download debris is always removed - by its job, at exit, or by the
 *        next start after a crash - and never out from under a live process.
 *
 * What prompted it (2026-09-23): 587 MB of source-build archives from one
 * run four days earlier, still in %TEMP% as `kai7F9C.tmp` and friends;
 * corpus unpacks kept "for the next attempt" that never looked; one
 * installer per version in updates/, for ever.
 *
 * The sweep tests run against a folder of their own, never the real
 * scratch root, so a KaiwaLens running on the same machine is not touched.
 */

#include <gtest/gtest.h>

#include "update/scratch.hh"
#include "update/update_checker.hh"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>

#ifdef _WIN32
#include <windows.h>
#else
#include <unistd.h>
#endif

namespace fs = std::filesystem;

namespace
{
uint32_t selfPid()
{
#ifdef _WIN32
    return static_cast<uint32_t>(GetCurrentProcessId()); // a DWORD
#else
    return static_cast<uint32_t>(getpid());
#endif
}

void write(const fs::path &path, std::size_t bytes)
{
    fs::create_directories(path.parent_path());
    std::ofstream(path, std::ios::binary) << std::string(bytes, 'x');
}

class ScratchTest : public ::testing::Test
{
  protected:
    fs::path dir_;

    void SetUp() override
    {
        dir_ = fs::temp_directory_path() / "kaiwa_scratch_test";
        fs::remove_all(dir_);
        fs::create_directories(dir_);
    }

    void TearDown() override
    {
        std::error_code ec;
        fs::remove_all(dir_, ec);
    }
};
} // namespace

// ──────────────────────────────────────────────────────────────────────
// A job's folder goes when the job does.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, JobRemovesItsFolderAndEverythingInIt)
{
    fs::path where;
    {
        const Scratch::Job job("test");
        ASSERT_FALSE(job.path().empty()) << "this platform has a temp directory";
        where = job.path();
        const std::string file = Scratch::newFile("dl");
        ASSERT_FALSE(file.empty());
        EXPECT_EQ(fs::path(file).parent_path(), where) << "newFile belongs to the running job";
        write(file, 4096);
    }
    EXPECT_FALSE(fs::exists(where)) << "the job's folder must be gone the moment the job is";
}

// ──────────────────────────────────────────────────────────────────────
// And on the paths nobody writes cleanup for. A job is a scope, not a
// code path, so an exception out of the middle of a download removes it.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, JobIsRemovedWhenAnExceptionLeavesIt)
{
    fs::path where;
    EXPECT_THROW(
        {
            const Scratch::Job job("throws");
            where = job.path();
            write(fs::path(Scratch::newFile("half")), 1024);
            throw std::runtime_error("the network went away");
        },
        std::runtime_error);
    ASSERT_FALSE(where.empty());
    EXPECT_FALSE(fs::exists(where));
}

// ──────────────────────────────────────────────────────────────────────
// Nesting: the compilers ask for temp files from deep inside, and must
// land in whichever job is innermost - then the outer one again after.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, NewFileFollowsTheInnermostJob)
{
    const Scratch::Job outer("outer");
    fs::path innerPath;
    {
        const Scratch::Job inner("inner");
        innerPath = inner.path();
        EXPECT_EQ(fs::path(Scratch::newFile("a")).parent_path(), inner.path());
    }
    EXPECT_FALSE(fs::exists(innerPath));
    EXPECT_EQ(fs::path(Scratch::newFile("b")).parent_path(), outer.path()) << "the outer job is current again";
}

// ──────────────────────────────────────────────────────────────────────
// THE crash rule: a folder whose process is gone is removed at startup.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, SweepRemovesWhatDeadProcessesLeft)
{
    // No process has this id: Windows ids are multiples of four and far
    // below this, and Linux caps pid_max well under it.
    const fs::path dead = dir_ / "2147483601";
    write(dead / "dictionary-3" / "dict-7.tmp", 8192);
    write(dead / "corpus-4" / "corpus.download", 4096);

    const auto report = Scratch::sweep(dir_);

    EXPECT_FALSE(fs::exists(dead));
    EXPECT_EQ(report.folders, 1u);
    EXPECT_EQ(report.bytes, 8192u + 4096u);
}

// ──────────────────────────────────────────────────────────────────────
// And never one whose process still runs. The KaiwaLens install ships
// kaiwa_cli beside the application; the two can run at once, and one
// starting up must not delete the other's download in flight. Our own id stands in
// for "a live process" - it is the one live process we can name.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, SweepLeavesALiveProcessAlone)
{
    const fs::path live = dir_ / std::to_string(selfPid());
    write(live / "corpus-1" / "corpus.download", 4096);

    const auto report = Scratch::sweep(dir_);

    EXPECT_TRUE(fs::exists(live / "corpus-1" / "corpus.download"));
    EXPECT_EQ(report.folders, 0u);
}

// ──────────────────────────────────────────────────────────────────────
// Installer staging: keep what is still on offer, drop what an update
// used up, and never touch what is not ours to judge.
// ──────────────────────────────────────────────────────────────────────
TEST_F(ScratchTest, InstallerStagingKeepsOnlyWhatIsStillOnOffer)
{
    write(dir_ / "KaiwaLensInstaller-0.40.31.exe", 100);      // older: installed long ago
    write(dir_ / "KaiwaLensInstaller-0.40.33.exe", 200);      // this version: just installed
    write(dir_ / "KaiwaLensInstaller-0.40.34.exe", 300);      // newer: declined, still on offer
    write(dir_ / "KaiwaLensInstaller-0.40.35.exe.part", 400); // unfinished, still on offer: resumed next time
    write(dir_ / "KaiwaLensInstaller-0.40.32.exe.part", 70);  // unfinished, and superseded
    write(dir_ / "stray.bin.part", 80);                       // unfinished, and not an installer of ours
    write(dir_ / "install.log", 50);                          // the only account of the last update
    write(dir_ / "something-else.exe", 60);                   // not ours to judge

    const auto freed = Update::pruneInstallerStaging(dir_.string(), "KaiwaLensInstaller-", "0.40.33");

    EXPECT_FALSE(fs::exists(dir_ / "KaiwaLensInstaller-0.40.31.exe"));
    EXPECT_FALSE(fs::exists(dir_ / "KaiwaLensInstaller-0.40.33.exe"));
    EXPECT_TRUE(fs::exists(dir_ / "KaiwaLensInstaller-0.40.34.exe")) << "a declined update must not be re-downloaded";
    EXPECT_TRUE(fs::exists(dir_ / "KaiwaLensInstaller-0.40.35.exe.part"))
        << "an unfinished download of an update still on offer is resumed, not thrown away (spec 017 T014)";
    EXPECT_FALSE(fs::exists(dir_ / "KaiwaLensInstaller-0.40.32.exe.part"));
    EXPECT_FALSE(fs::exists(dir_ / "stray.bin.part"));
    EXPECT_TRUE(fs::exists(dir_ / "install.log"));
    EXPECT_TRUE(fs::exists(dir_ / "something-else.exe"));
    EXPECT_EQ(freed, 100u + 200u + 70u + 80u);
}
