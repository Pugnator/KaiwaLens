/**
 * @file tst_locations.cc
 * @brief Where things live on each system (spec 026 T011, FR-011,
 * data-model.md "LocationSet").
 *
 * Windows keeps everything beside the executable, as it always has. An
 * AppImage is read-only, so on Linux what the application writes goes to
 * the XDG folders; a build tree keeps the beside-the-binary habit so the
 * developer loop does not change. The environment is injected, so every
 * rule is checked here on either system.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/locations.hpp"

#include <map>
#include <string>

using namespace Kaiwa::Platform;
namespace fs = std::filesystem;

namespace
{
LocationInputs onLinux(std::map<std::string, std::string> env, bool devBuild = false)
{
    LocationInputs in;
    in.appId = "KaiwaLens";
    in.executableDir = "/tmp/.mount_KaiwaXYZ/usr/bin";
    in.windows = false;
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

std::string at(LocationRole role, const LocationInputs &in)
{
    return resolveLocation(role, in).generic_string();
}
} // namespace

TEST(Locations, WindowsKeepsEverythingBesideTheExecutable)
{
    LocationInputs in;
    in.appId = "KaiwaLens";
    in.executableDir = "C:/Users/me/AppData/Roaming/KaiwaLens";
    in.windows = true;
    in.getenv = [](const char *) -> const char * { return nullptr; };
    for (auto role : {LocationRole::Resources, LocationRole::Config, LocationRole::Data, LocationRole::State,
                      LocationRole::Runtime})
    {
        EXPECT_EQ(at(role, in), "C:/Users/me/AppData/Roaming/KaiwaLens");
    }
    EXPECT_EQ(at(LocationRole::Cache, in), "C:/Users/me/AppData/Roaming/KaiwaLens/updates")
        << "update staging: <db parent>/updates, as kotoba_app has it";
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
    for (auto role :
         {LocationRole::Config, LocationRole::Data, LocationRole::State, LocationRole::Cache, LocationRole::Runtime})
    {
        const std::string path = at(role, in);
        EXPECT_EQ(path.rfind("/tmp/.mount_KotobaQ1", 0), std::string::npos) << path;
        EXPECT_EQ(path.rfind("/home/aki/Apps", 0), std::string::npos) << path;
    }
    // Only what the program ships is read from the image.
    EXPECT_EQ(at(LocationRole::Resources, in), "/tmp/.mount_KotobaQ1/usr/share/kaiwalens");
}
