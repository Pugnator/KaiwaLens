/**
 * @file tst_path_overrides.cc
 * @brief A host's places win over the folder beside the executable (spec
 * 026 T030, research R12).
 *
 * A Linux package runs from a read-only image, so its shell names where
 * settings, data, models and logs go. Windows names none of them and keeps
 * everything beside the executable: the defaults are checked too.
 */

#include <gtest/gtest.h>

#include "settings/manager.hh"

#include <filesystem>
#include <fstream>

namespace
{
/// Every test leaves the overrides as it found them: none.
class PathOverrides : public ::testing::Test
{
  protected:
    void TearDown() override
    {
        Settings::setPathOverrides({});
    }
};
} // namespace

TEST_F(PathOverrides, WithoutOverridesEverythingIsBesideTheExecutable)
{
    Settings::setPathOverrides({});
    const std::string exeDir = Settings::SettingsManager::get().getRunningProcessDirectory();
    ASSERT_FALSE(exeDir.empty());
    EXPECT_EQ(Settings::getResourcesDir(), exeDir);
    EXPECT_EQ(Settings::getModelsDir(), exeDir + "/models");
    // The log and the metrics stay where they always were: the working
    // directory, which the installed shortcut makes the executable's.
    EXPECT_EQ(Settings::getStatePath("log.txt"), "log.txt");
    EXPECT_EQ(Settings::SettingsManager::get().getAppDir(), exeDir);
}

TEST_F(PathOverrides, EachOverrideWins)
{
    const std::filesystem::path home = std::filesystem::temp_directory_path() / "kaiwa-overrides";
    Settings::PathOverrides places;
    places.configFile = (home / "config" / "config.yml").string();
    places.appDir = (home / "data").string();
    places.resourcesDir = (home / "resources").string();
    places.modelsDir = (home / "data" / "models").string();
    places.stateDir = (home / "state").string();
    Settings::setPathOverrides(places);

    EXPECT_EQ(Settings::SettingsManager::get().getAppDir(), places.appDir);
    EXPECT_EQ(Settings::getResourcesDir(), places.resourcesDir);
    EXPECT_EQ(Settings::getModelsDir(), places.modelsDir);
    EXPECT_EQ(std::filesystem::path(Settings::getStatePath("log.txt")), home / "state" / "log.txt");
    EXPECT_EQ(std::filesystem::path(Settings::getStatePath("metrics")), home / "state" / "metrics");
    EXPECT_EQ(Settings::getPathOverrides().configFile, places.configFile);
}

TEST_F(PathOverrides, ADownloadedModelWinsOverTheShippedOne)
{
    namespace fs = std::filesystem;
    const fs::path home = fs::temp_directory_path() / "kaiwa-shipped";
    fs::remove_all(home);
    fs::create_directories(home / "data" / "models" / "ppocr");
    fs::create_directories(home / "resources" / "models" / "ppocr");
    Settings::PathOverrides places;
    places.appDir = (home / "data").string();
    places.modelsDir = (home / "data" / "models").string();
    places.resourcesDir = (home / "resources").string();
    Settings::setPathOverrides(places);

    // Only the shipped copy: that one.
    EXPECT_EQ(fs::path(Settings::resolveShippedFile("models/ppocr/det.onnx")),
              home / "resources" / "models" / "ppocr" / "det.onnx");
    // A download lands in the models folder, and wins.
    std::ofstream(home / "data" / "models" / "ppocr" / "det.onnx") << "new";
    EXPECT_EQ(fs::path(Settings::resolveShippedFile("models/ppocr/det.onnx")),
              home / "data" / "models" / "ppocr" / "det.onnx");
    // Anything else is looked for in the app folder, then the resources.
    EXPECT_EQ(fs::path(Settings::resolveShippedFile("fonts/extra.ttf")), home / "resources" / "fonts" / "extra.ttf");
    // An absolute path is the learner's own choice: as given.
    const std::string absolute = (home / "mine.onnx").string();
    EXPECT_EQ(Settings::resolveShippedFile(absolute), absolute);
    fs::remove_all(home);
}

// Spec 028 T037 (spec 032 T035): on the Mac the shipped files are inside
// the application bundle, KaiwaLens.app/Contents/Resources, and are found
// there when no download has replaced them.
TEST_F(PathOverrides, AResourcesFolderInsideABundleResolvesShippedFiles)
{
    namespace fs = std::filesystem;
    const fs::path home = fs::temp_directory_path() / "kaiwa-bundle";
    fs::remove_all(home);
    const fs::path resources = home / "KaiwaLens.app" / "Contents" / "Resources";
    fs::create_directories(resources / "models" / "ppocr");
    std::ofstream(resources / "models" / "ppocr" / "det.onnx") << "shipped";
    fs::create_directories(home / "Library" / "Application Support" / "KaiwaLens" / "models");
    Settings::PathOverrides places;
    places.appDir = (home / "Library" / "Application Support" / "KaiwaLens").string();
    places.modelsDir = (home / "Library" / "Application Support" / "KaiwaLens" / "models").string();
    places.resourcesDir = resources.string();
    Settings::setPathOverrides(places);

    EXPECT_EQ(fs::path(Settings::resolveShippedFile("models/ppocr/det.onnx")),
              resources / "models" / "ppocr" / "det.onnx");
    fs::remove_all(home);
}

TEST_F(PathOverrides, WithoutPlacesShippedFilesStayAsGiven)
{
    // Windows: relative to the working directory, as always - never made
    // absolute through the executable's ANSI-code-page folder name.
    Settings::setPathOverrides({});
    EXPECT_EQ(Settings::resolveShippedFile("models/ppocr/det.onnx"), "models/ppocr/det.onnx");
}

TEST_F(PathOverrides, AnEmptyFieldKeepsItsDefault)
{
    Settings::PathOverrides places;
    places.stateDir = "/var/tmp/kaiwa-state";
    Settings::setPathOverrides(places);
    const std::string exeDir = Settings::SettingsManager::get().getRunningProcessDirectory();
    EXPECT_EQ(Settings::getResourcesDir(), exeDir);
    EXPECT_EQ(Settings::SettingsManager::get().getAppDir(), exeDir);
}
