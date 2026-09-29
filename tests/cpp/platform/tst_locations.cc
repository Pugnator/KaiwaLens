/**
 * @file tst_locations.cc
 * @brief Where things live on each system (spec 026 T011, FR-011; spec 027
 * T003; data-model.md "LocationSet").
 *
 * Nothing an installed copy writes is beside its executable: on Windows it
 * goes to the roaming and local application data folders, in either install
 * mode; on Linux, to the XDG folders (an AppImage is read-only). A build
 * tree, on any system, keeps the beside-the-binary habit so the developer
 * loop does not change. The environment and the known folders are
 * injected, so every rule is checked here on either system.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/locations.hh"

#include <array>
#include <map>
#include <string>
#include <string_view>

using namespace Kaiwa::Platform;

namespace
{
LocationInputs onLinux(std::map<std::string, std::string> env, bool devBuild = false)
{
    LocationInputs in;
    in.appId = "KaiwaLens";
    in.executableDir = "/tmp/.mount_KaiwaXYZ/usr/bin";
    in.windows = false; //-V1048
    in.devBuild = devBuild;
    in.uid = "1000";
    auto shared = std::make_shared<std::map<std::string, std::string>>(std::move(env));
    in.getenv = [shared](const char *name) -> const char *
    {
        const auto found = shared->find(name);
        return found == shared->end() ? nullptr : found->second.c_str();
    };
    return in;
}

/// A per-user install, with the known folders Windows gives the account.
LocationInputs onWindows(bool devBuild = false)
{
    LocationInputs in;
    in.appId = "KaiwaLens";
    in.executableDir = "C:/Users/aki/AppData/Local/Programs/KaiwaLens";
    in.roamingAppData = "C:/Users/aki/AppData/Roaming";
    in.localAppData = "C:/Users/aki/AppData/Local";
    in.windows = true;
    in.devBuild = devBuild;
    in.getenv = [](const char *) -> const char * { return nullptr; };
    return in;
}

std::string at(LocationRole role, const LocationInputs &in)
{
    return resolveLocation(role, in).generic_string();
}

constexpr std::array<LocationRole, 6> kWritten{LocationRole::Config, LocationRole::Data,       LocationRole::State,
                                               LocationRole::Cache,  LocationRole::CrashDumps, LocationRole::Runtime};
} // namespace

TEST(Locations, AnInstalledWindowsCopyWritesToTheKnownFolders)
{
    // Spec 027 FR-005: settings roam with the account; the databases, the
    // log, update staging and crash dumps stay on this machine.
    const auto in = onWindows();
    EXPECT_EQ(at(LocationRole::Resources, in), "C:/Users/aki/AppData/Local/Programs/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Config, in), "C:/Users/aki/AppData/Roaming/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "C:/Users/aki/AppData/Local/KaiwaLens");
    EXPECT_EQ(at(LocationRole::State, in), "C:/Users/aki/AppData/Local/KaiwaLens/logs");
    EXPECT_EQ(at(LocationRole::Cache, in), "C:/Users/aki/AppData/Local/KaiwaLens/updates");
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "C:/Users/aki/AppData/Local/KaiwaLens/crashdumps");
    for (auto role : kWritten)
    {
        const std::string path = at(role, in);
        EXPECT_EQ(path.rfind(in.executableDir.generic_string(), 0), std::string::npos) << path;
    }
}

TEST(Locations, AnAllUsersInstallWritesToTheSameFoldersAsAPerUserOne)
{
    // Program Files is read-only to the learner; what they write is theirs.
    auto in = onWindows();
    in.executableDir = "C:/Program Files/KaiwaLens";
    EXPECT_EQ(at(LocationRole::Resources, in), "C:/Program Files/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Config, in), "C:/Users/aki/AppData/Roaming/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "C:/Users/aki/AppData/Local/KaiwaLens");
    for (auto role : kWritten)
    {
        const std::string path = at(role, in);
        EXPECT_EQ(path.rfind("C:/Program Files", 0), std::string::npos) << path;
    }
}

TEST(Locations, AWindowsBuildTreeKeepsEverythingBesideTheBinary)
{
    auto in = onWindows(/*devBuild=*/true);
    in.executableDir = "E:/work/KaiwaLens/build/bin";
    for (auto role : {LocationRole::Resources, LocationRole::Config, LocationRole::Data, LocationRole::State,
                      LocationRole::Runtime})
    {
        EXPECT_EQ(at(role, in), "E:/work/KaiwaLens/build/bin");
    }
    EXPECT_EQ(at(LocationRole::Cache, in), "E:/work/KaiwaLens/build/bin/updates")
        << "update staging: <db parent>/updates, as kotoba_app has it";
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "E:/work/KaiwaLens/build/bin/crashdumps");
}

TEST(Locations, KotobaBattleHasItsOwnWindowsFolders)
{
    auto in = onWindows();
    in.appId = "KotobaBattle";
    in.executableDir = "C:/Users/aki/AppData/Local/Programs/KotobaBattle";
    EXPECT_EQ(at(LocationRole::Config, in), "C:/Users/aki/AppData/Roaming/KotobaBattle");
    EXPECT_EQ(at(LocationRole::Data, in), "C:/Users/aki/AppData/Local/KotobaBattle");
    EXPECT_EQ(at(LocationRole::State, in), "C:/Users/aki/AppData/Local/KotobaBattle/logs");
}

TEST(Locations, WithoutAKnownFolderWindowsFallsBackToTheProgramFolder)
{
    // processLocationInputs logs why; the program still starts, with its
    // files where the old layout had them.
    auto in = onWindows();
    in.roamingAppData.clear();
    in.localAppData.clear();
    EXPECT_EQ(at(LocationRole::Config, in), "C:/Users/aki/AppData/Local/Programs/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "C:/Users/aki/AppData/Local/Programs/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Cache, in), "C:/Users/aki/AppData/Local/Programs/KaiwaLens/updates");
}

TEST(Locations, AnAppImageWritesToTheXdgFolders)
{
    const auto in = onLinux({{"HOME", "/home/aki"},
                             {"APPIMAGE", "/home/aki/Apps/KaiwaLens.AppImage"},
                             {"APPDIR", "/tmp/.mount_KaiwaXYZ"},
                             {"XDG_RUNTIME_DIR", "/run/user/1000"}});
    EXPECT_EQ(at(LocationRole::Config, in), "/home/aki/.config/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "/home/aki/.local/share/KaiwaLens");
    EXPECT_EQ(at(LocationRole::State, in), "/home/aki/.local/state/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Cache, in), "/home/aki/.cache/KaiwaLens/updates");
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "/home/aki/.local/state/KaiwaLens/crashdumps");
    EXPECT_EQ(at(LocationRole::Resources, in), "/tmp/.mount_KaiwaXYZ/usr/share/kaiwalens");
    EXPECT_EQ(at(LocationRole::Runtime, in), "/run/user/1000/KaiwaLens");
}

TEST(Locations, XdgVariablesWinOverTheDefaults)
{
    const auto in = onLinux({{"HOME", "/home/aki"},
                             {"APPIMAGE", "/a.AppImage"},
                             {"APPDIR", "/mnt"},
                             {"XDG_CONFIG_HOME", "/cfg"},
                             {"XDG_DATA_HOME", "/data"},
                             {"XDG_STATE_HOME", "/state"},
                             {"XDG_CACHE_HOME", "/cache"}});
    EXPECT_EQ(at(LocationRole::Config, in), "/cfg/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "/data/KaiwaLens");
    EXPECT_EQ(at(LocationRole::State, in), "/state/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Cache, in), "/cache/KaiwaLens/updates");
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "/state/KaiwaLens/crashdumps");
}

TEST(Locations, ARelativeXdgVariableIsIgnoredAsTheSpecificationSays)
{
    const auto in = onLinux(
        {{"HOME", "/home/aki"}, {"APPIMAGE", "/a.AppImage"}, {"APPDIR", "/mnt"}, {"XDG_DATA_HOME", "relative/path"}});
    EXPECT_EQ(at(LocationRole::Data, in), "/home/aki/.local/share/KaiwaLens");
}

TEST(Locations, ABuildTreeKeepsTheWindowsHabit)
{
    auto in = onLinux({{"HOME", "/home/aki"}}, /*devBuild=*/true);
    in.executableDir = "/work/build/bin";
    for (auto role : {LocationRole::Resources, LocationRole::Config, LocationRole::Data, LocationRole::State})
    {
        EXPECT_EQ(at(role, in), "/work/build/bin");
    }
    EXPECT_EQ(at(LocationRole::Cache, in), "/work/build/bin/updates");
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "/work/build/bin/crashdumps");
}

TEST(Locations, NoRuntimeDirectoryFallsBackToAPrivateTmpFolder)
{
    const auto in = onLinux({{"HOME", "/home/aki"}, {"APPIMAGE", "/a.AppImage"}, {"APPDIR", "/mnt"}});
    EXPECT_EQ(at(LocationRole::Runtime, in), "/tmp/KaiwaLens-1000");
}

TEST(Locations, EachApplicationHasItsOwnFolders)
{
    auto in = onLinux({{"HOME", "/home/aki"}, {"APPIMAGE", "/k.AppImage"}, {"APPDIR", "/mnt"}});
    in.appId = "KotobaBattle";
    EXPECT_EQ(at(LocationRole::Data, in), "/home/aki/.local/share/KotobaBattle");
    EXPECT_EQ(at(LocationRole::Config, in), "/home/aki/.config/KotobaBattle");
}

TEST(Locations, AnInstalledCopyThatIsNotAnAppImageStillUsesXdg)
{
    // A distribution package or a copy unpacked with --appimage-extract:
    // not a build tree, so it writes where the learner's data belongs, and
    // reads its resources from beside the binary.
    auto in = onLinux({{"HOME", "/home/aki"}});
    in.executableDir = "/opt/kaiwalens/usr/bin";
    EXPECT_EQ(at(LocationRole::Data, in), "/home/aki/.local/share/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Resources, in), "/opt/kaiwalens/usr/share/kaiwalens");
}

TEST(Locations, TheDebPackageReadsUsrShareAndWritesTheXdgFolders)
{
    // Spec 026 T106: the .deb installs the binary itself as /usr/bin/kaiwalens,
    // so the rule that finds share/kaiwalens beside the binary's bin finds
    // /usr/share/kaiwalens, where the package puts the models. Nothing the
    // program writes may land under /usr.
    auto in = onLinux({{"HOME", "/home/aki"}, {"XDG_RUNTIME_DIR", "/run/user/1000"}});
    in.executableDir = "/usr/bin";
    EXPECT_EQ(at(LocationRole::Resources, in), "/usr/share/kaiwalens");
    EXPECT_EQ(at(LocationRole::Config, in), "/home/aki/.config/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "/home/aki/.local/share/KaiwaLens");
    EXPECT_EQ(at(LocationRole::State, in), "/home/aki/.local/state/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Cache, in), "/home/aki/.cache/KaiwaLens/updates");
    EXPECT_EQ(at(LocationRole::Runtime, in), "/run/user/1000/KaiwaLens");
}

TEST(Locations, EveryCopyButABuildTreeNamesItsFoldersToTheCore)
{
    // The applications name their folders to kaiwa_core only when this is
    // true. KaiwaLens did not ask at all until 2026-09-27, and its .deb wrote
    // its log and settings into the folder it was started from; until spec
    // 027 a Windows install kept them in its program folder.
    auto package = onLinux({{"HOME", "/home/aki"}});
    package.executableDir = "/usr/bin";
    EXPECT_TRUE(keepsFilesApart(package));
    EXPECT_TRUE(keepsFilesApart(onWindows()));

    EXPECT_FALSE(keepsFilesApart(onLinux({{"HOME", "/home/aki"}}, /*devBuild=*/true)));
    EXPECT_FALSE(keepsFilesApart(onWindows(/*devBuild=*/true)));
}

TEST(Locations, InAnAppImageNothingWritableIsBesideTheBinary)
{
    // Spec 026 T040: the image is read-only, and nothing Kotoba Battle keeps
    // - settings, match history, the log, update staging, the lock - may
    // resolve inside the mounted image or beside the file it was run from.
    auto in = onLinux({{"HOME", "/home/aki"},
                       {"APPIMAGE", "/home/aki/Apps/KotobaBattle-x86_64.AppImage"},
                       {"APPDIR", "/tmp/.mount_KotobaQ1"},
                       {"XDG_RUNTIME_DIR", "/run/user/1000"}});
    in.appId = "KotobaBattle";
    in.executableDir = "/tmp/.mount_KotobaQ1/usr/bin";
    for (auto role : kWritten)
    {
        const std::string path = at(role, in);
        EXPECT_EQ(path.rfind("/tmp/.mount_KotobaQ1", 0), std::string::npos) << path;
        EXPECT_EQ(path.rfind("/home/aki/Apps", 0), std::string::npos) << path;
    }
    // Only what the program ships is read from the image.
    EXPECT_EQ(at(LocationRole::Resources, in), "/tmp/.mount_KotobaQ1/usr/share/kaiwalens");
}

// macOS (spec 028 T014, data-model.md "LocationSet"): each role in the
// per-user Library folder macOS keeps for it, and nothing inside the bundle,
// whose signature a written file would break (FR-009).
namespace
{
LocationInputs onMac(std::string executableDir, bool devBuild = false)
{
    LocationInputs in;
    in.appId = "KaiwaLens";
    in.executableDir = std::move(executableDir);
    in.macos = true;
    in.devBuild = devBuild;
    in.uid = "501";
    in.userTempDir = "/var/folders/xy/abc123/T";
    in.getenv = [](const char *name) -> const char *
    { return std::string_view(name) == "HOME" ? "/Users/aki" : nullptr; };
    return in;
}
} // namespace

TEST(Locations, AMacBundleWritesToTheLibraryFolders)
{
    const auto in = onMac("/Applications/KaiwaLens.app/Contents/MacOS");
    EXPECT_EQ(at(LocationRole::Resources, in), "/Applications/KaiwaLens.app/Contents/Resources");
    EXPECT_EQ(at(LocationRole::Config, in), "/Users/aki/Library/Application Support/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Data, in), "/Users/aki/Library/Application Support/KaiwaLens");
    EXPECT_EQ(at(LocationRole::State, in), "/Users/aki/Library/Logs/KaiwaLens");
    EXPECT_EQ(at(LocationRole::Cache, in), "/Users/aki/Library/Caches/KaiwaLens/updates");
    // macOS writes the crash reports; the program only names where.
    EXPECT_EQ(at(LocationRole::CrashDumps, in), "/Users/aki/Library/Logs/DiagnosticReports");
    EXPECT_EQ(at(LocationRole::Runtime, in), "/var/folders/xy/abc123/T/KaiwaLens-runtime");
    EXPECT_TRUE(keepsFilesApart(in));
}

TEST(Locations, NothingAMacBundleWritesIsInsideIt)
{
    for (const char *app : {"KaiwaLens", "KotobaBattle"})
    {
        auto in = onMac(std::string("/Users/aki/Desktop/") + app + ".app/Contents/MacOS");
        in.appId = app;
        for (auto role : kWritten)
        {
            const std::string path = at(role, in);
            EXPECT_EQ(path.find(".app/"), std::string::npos) << path;
        }
    }
}

TEST(Locations, AMacBuildTreeKeepsItsFilesBesideTheBundleNotInIt)
{
    // build/bin/KaiwaLens.app/Contents/MacOS/kaiwa_app: "beside the binary"
    // would be inside the signed bundle. The build tree's folder is the one
    // the bundle is in, and the core is told so.
    const auto in = onMac("/Users/aki/KaiwaLens/build/bin/KaiwaLens.app/Contents/MacOS", /*devBuild=*/true);
    for (auto role : {LocationRole::Resources, LocationRole::Config, LocationRole::Data, LocationRole::State})
    {
        EXPECT_EQ(at(role, in), "/Users/aki/KaiwaLens/build/bin");
    }
    EXPECT_EQ(at(LocationRole::Cache, in), "/Users/aki/KaiwaLens/build/bin/updates");
    EXPECT_TRUE(keepsFilesApart(in));
}

TEST(Locations, AMacBuildTreeOutsideABundleIsLikeAnyOther)
{
    // kaiwa_cli and the tests: plain executables in build/bin.
    const auto in = onMac("/Users/aki/KaiwaLens/build/bin", /*devBuild=*/true);
    EXPECT_EQ(at(LocationRole::Data, in), "/Users/aki/KaiwaLens/build/bin");
    EXPECT_FALSE(keepsFilesApart(in));
}

TEST(Locations, TheBuildTreeMarkerIsLookedForBesideTheBundleToo)
{
    EXPECT_EQ(buildTreeFolder("/w/build/bin/KaiwaLens.app/Contents/MacOS").generic_string(), "/w/build/bin");
    EXPECT_EQ(buildTreeFolder("/w/build/bin").generic_string(), "/w/build/bin");
    // Only a real bundle's executable folder counts.
    EXPECT_EQ(buildTreeFolder("/w/build/bin/KaiwaLens/Contents/MacOS").generic_string(),
              "/w/build/bin/KaiwaLens/Contents/MacOS");
}

TEST(Locations, WithoutAUserTempFolderTheMacRuntimeIsAPrivateTmpFolder)
{
    auto in = onMac("/Applications/KaiwaLens.app/Contents/MacOS");
    in.userTempDir.clear();
    EXPECT_EQ(at(LocationRole::Runtime, in), "/tmp/KaiwaLens-501");
}

TEST(Locations, TheMacRuntimeFolderIsNotTheCoresScratchRoot)
{
    // kaiwa_core keeps scratch space in <temp>/<App> and sweeps from it
    // every entry not named for a running process. The lock and the socket
    // lived there, and the sweep took them from a running copy: a second
    // start found the lock free and ran too (2026-09-29).
    const auto in = onMac("/Applications/KaiwaLens.app/Contents/MacOS");
    const std::string runtime = at(LocationRole::Runtime, in);
    EXPECT_NE(runtime, "/var/folders/xy/abc123/T/KaiwaLens");
    EXPECT_EQ(runtime.rfind("/var/folders/xy/abc123/T/KaiwaLens/", 0), std::string::npos) << runtime;
}
