#include <cstdint>
#include <gtest/gtest.h>

#include "settings/manager.hh"

#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <format>
#include <fstream>
#include <iterator>
#include <random>
#include <string>
#include <vector>
#include <system_error>

#ifndef _WIN32
#include <sys/wait.h>
#else
#include <windows.h>
#endif

namespace
{
std::filesystem::path generateUniqueTempPath(const std::string &prefix, const std::string &suffix)
{
    static thread_local std::mt19937 mt(std::random_device{}());
    std::uniform_int_distribution<int32_t> dist(0, 0xFFFF);
    std::filesystem::path candidate;
    do
    {
        // No fixed buffer: a long prefix would have cut the suffix off.
        const int32_t high = dist(mt);
        const int32_t low = dist(mt);
        candidate =
            std::filesystem::temp_directory_path() / std::format("{}-{:04x}-{:04x}{}", prefix, high, low, suffix);
    } while (std::filesystem::exists(candidate));
    return candidate;
}

std::filesystem::path makeTemporaryConfigCopy(const std::filesystem::path &source)
{
    auto tempRoot = std::filesystem::temp_directory_path() / std::filesystem::path("kaiwa_cli_config_tests");
    std::filesystem::create_directories(tempRoot);

    std::filesystem::path tempFile;
    do
    {
        tempFile = generateUniqueTempPath("config", ".yml");
        tempFile = tempRoot / tempFile.filename();
    } while (std::filesystem::exists(tempFile));

    std::filesystem::copy_file(source, tempFile, std::filesystem::copy_options::overwrite_existing);
    return tempFile;
}

void replaceDictDir(std::filesystem::path &configPath, const std::string &newValue)
{
    std::ifstream in(configPath);
    ASSERT_TRUE(in.is_open()) << "Failed to open temporary config for reading";
    std::string contents((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    in.close();

    const std::string key = "dict_dir:";
    auto pos = contents.find(key);
    ASSERT_NE(pos, std::string::npos) << "dict_dir key missing in config";
    auto lineEnd = contents.find('\n', pos);
    const auto replaceLength = (lineEnd == std::string::npos) ? contents.size() - pos : lineEnd - pos;
    contents.replace(pos, replaceLength, key + " " + newValue);

    std::ofstream out(configPath, std::ios::trunc);
    ASSERT_TRUE(out.is_open()) << "Failed to open temporary config for writing";
    out << contents;
    out.close();
}

std::filesystem::path executableDirectory()
{
#ifdef _WIN32
    wchar_t buffer[MAX_PATH];
    const DWORD len = GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    if (len == 0)
    {
        return {};
    }
    return std::filesystem::path(buffer).parent_path();
#else
    std::error_code ec;
    auto link = std::filesystem::read_symlink("/proc/self/exe", ec);
    if (ec)
    {
        return {};
    }
    return link.parent_path();
#endif
}

std::filesystem::path findCliExecutable()
{
    const std::filesystem::path original =
        std::filesystem::path(::testing::UnitTest::GetInstance()->original_working_dir());
    const std::filesystem::path cwd = std::filesystem::current_path();
    const std::filesystem::path exeDir = executableDirectory();

    std::vector<std::filesystem::path> searchDirs;
    if (!original.empty())
    {
        searchDirs.push_back(original);
        searchDirs.push_back(original / "bin");
        searchDirs.push_back(original / "build");
        searchDirs.push_back(original / "build" / "bin");
    }

    if (!cwd.empty())
    {
        searchDirs.push_back(cwd);
        searchDirs.push_back(cwd / "bin");
        if (cwd.has_parent_path())
        {
            searchDirs.push_back(cwd.parent_path());
            searchDirs.push_back(cwd.parent_path() / "bin");
        }
    }

    if (!exeDir.empty())
    {
        searchDirs.push_back(exeDir);
        if (exeDir.has_parent_path())
        {
            const auto parent = exeDir.parent_path();
            searchDirs.push_back(parent);
            searchDirs.push_back(parent / "bin");
        }
    }

    const std::string names[] = {"kaiwa_cli", "kaiwa_cli.exe"};

    for (const auto &dir : searchDirs)
    {
        if (dir.empty())
        {
            continue;
        }

        for (const auto &name : names)
        {
            const auto candidate = dir / name;
            if (std::filesystem::exists(candidate))
            {
                return candidate;
            }
        }
    }

    return {};
}

std::string quotePath(const std::filesystem::path &path)
{
    std::string quoted = "\"";
    quoted += path.string();
    quoted += "\"";
    return quoted;
}
} // namespace

TEST(SettingsManagerConfig, ReloadsCustomConfig)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();
    const auto originalDictDir = manager.getDictDir();

    ASSERT_FALSE(originalPath.empty()) << "Original config path should not be empty";
    ASSERT_TRUE(std::filesystem::exists(originalPath)) << "Default config file is missing: " << originalPath;

    auto tempConfig = makeTemporaryConfigCopy(originalPath);
    replaceDictDir(tempConfig, "./test_cli_db/");

    ASSERT_TRUE(manager.reloadFromFile(tempConfig.string(), true));
    EXPECT_EQ(manager.getConfigPath(), tempConfig.string());
    EXPECT_EQ(manager.getDictDir(), "./test_cli_db/");

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    EXPECT_EQ(manager.getConfigPath(), originalPath);
    EXPECT_EQ(manager.getDictDir(), originalDictDir);

    std::error_code ec;
    std::filesystem::remove(tempConfig, ec);
}

TEST(SettingsManagerConfig, ReloadFromMissingFails)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();

    auto missingConfig = generateUniqueTempPath("missing-config", ".yml");
    ASSERT_FALSE(std::filesystem::exists(missingConfig));

    EXPECT_FALSE(manager.reloadFromFile(missingConfig.string(), false));
    EXPECT_EQ(manager.getConfigPath(), originalPath);
}

TEST(SettingsManagerConfig, ReloadCreatesDefaultWhenAllowed)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();

    ASSERT_FALSE(originalPath.empty()) << "Original config path should not be empty";
    ASSERT_TRUE(std::filesystem::exists(originalPath)) << "Default config file is missing: " << originalPath;

    auto tempConfig = generateUniqueTempPath("default-recreate", ".yml");
    const auto tempParent = tempConfig.parent_path();
    if (!tempParent.empty())
    {
        std::error_code dirEc;
        std::filesystem::create_directories(tempParent, dirEc);
        ASSERT_FALSE(dirEc) << "Failed to prepare temp directory: " << dirEc.message();
    }

    ASSERT_FALSE(std::filesystem::exists(tempConfig)) << "Temporary config already exists";

    ASSERT_TRUE(manager.reloadFromFile(tempConfig.string(), true))
        << "Reload should create default config when allowed";
    EXPECT_TRUE(std::filesystem::exists(tempConfig)) << "Default config was not created";
    EXPECT_EQ(manager.getConfigPath(), tempConfig.string());
    EXPECT_GT(manager.getConfigVersion(), 0);

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    EXPECT_EQ(manager.getConfigPath(), originalPath);

    std::error_code cleanupEc;
    std::filesystem::remove(tempConfig, cleanupEc);
}

TEST(SettingsManagerConfig, DottedSettersPreserveTheRestOfTheDocument)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();
    const auto originalDictDir = manager.getDictDir();
    auto tempConfig = makeTemporaryConfigCopy(originalPath);

    ASSERT_TRUE(manager.reloadFromFile(tempConfig.string(), true));
    manager.setInt("ui.word_lookup.width", 777);
    manager.setInt("ui.word_lookup.height", 555);
    ASSERT_TRUE(manager.save());

    ASSERT_TRUE(manager.reloadFromFile(tempConfig.string(), false));
    EXPECT_EQ(manager.getInt("ui.word_lookup.width", 0), 777);
    EXPECT_EQ(manager.getInt("ui.word_lookup.height", 0), 555);
    EXPECT_EQ(manager.getDictDir(), originalDictDir) << "walking a dotted key must not replace the YAML root";

    std::ifstream savedFile(tempConfig);
    const std::string saved((std::istreambuf_iterator<char>(savedFile)), std::istreambuf_iterator<char>());
    EXPECT_NE(saved.find("dictionaries:"), std::string::npos);
    EXPECT_NE(saved.find("width: 777"), std::string::npos);
    EXPECT_NE(saved.find("height: 555"), std::string::npos);

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    std::error_code ec;
    std::filesystem::remove(tempConfig, ec);
}

TEST(SettingsManagerConfig, ReadingASettingNeitherChangesTheDocumentNorCopiesIt)
{
    auto &manager = Settings::SettingsManager::get();
    const auto engine = manager.getString("ocr.engine", "");
    ASSERT_FALSE(engine.empty());
    // Keys that are not there, deeper than a scalar, and nested ones: none may create a node
    // or move the root, and each read goes on answering the same.
    for (int32_t round = 0; round < 3; ++round)
    {
        EXPECT_EQ(manager.getString("no.such.key", "fallback"), "fallback");
        EXPECT_EQ(manager.getInt("ocr.nope", 7), 7);
        EXPECT_EQ(manager.getString("ocr.engine.deeper", "deeper"), "deeper");
        EXPECT_TRUE(manager.getStringList("no.such.list").empty());
        EXPECT_EQ(manager.getInt("ocr.paddleocr.cpu_threads", 0), manager.getInt("ocr.paddleocr.cpu_threads", -1));
        EXPECT_EQ(manager.getString("ocr.engine", ""), engine);
    }
    EXPECT_EQ(manager.getString("ocr.nope", "still absent"), "still absent");

    // A read is not a copy of the document: this many would take seconds if each one were.
    const auto start = std::chrono::steady_clock::now();
    int64_t sum = 0;
    for (int32_t i = 0; i < 20000; ++i)
    {
        sum += manager.getInt("ocr.paddleocr.cpu_threads", 0);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    EXPECT_GT(sum, 0);
    EXPECT_LT(seconds, 1.0) << "20000 reads took " << seconds << " s";
}

TEST(SettingsManagerConfig, ValidButIncompleteConfigReceivesMissingDefaults)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();
    auto incomplete = generateUniqueTempPath("incomplete-config", ".yml");
    {
        std::ofstream out(incomplete);
        ASSERT_TRUE(out.is_open());
        out << "word_lookup: 560\n";
    }

    ASSERT_TRUE(manager.reloadFromFile(incomplete.string(), false));
    EXPECT_EQ(manager.getDictDir(), "./db/");
    EXPECT_EQ(manager.getInt("ui.word_lookup.width", 0), 820);
    EXPECT_EQ(manager.getInt("ui.word_lookup.height", 0), 720);
    EXPECT_EQ(manager.getInt("word_lookup", 0), 560) << "unknown user keys should survive default merging";

    std::ifstream repairedFile(incomplete);
    const std::string repaired((std::istreambuf_iterator<char>(repairedFile)), std::istreambuf_iterator<char>());
    EXPECT_NE(repaired.find("dictionaries:"), std::string::npos);
    EXPECT_NE(repaired.find("dict_dir:"), std::string::npos);

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    std::error_code ec;
    std::filesystem::remove(incomplete, ec);
}

TEST(KaiwaCliConfigOption, MissingConfigFails)
{
    const auto cliPath = findCliExecutable();
    ASSERT_FALSE(cliPath.empty()) << "Unable to locate kaiwa_cli executable";

    auto missingConfig = generateUniqueTempPath("missing-cli-config", ".yml");

    const std::string command = quotePath(cliPath) + " --config " + quotePath(missingConfig);
    // Our own freshly built CLI and a quoted temp path: nothing untrusted
    // reaches the shell, and the test needs the exit code, which
    // Platform::Process::launch does not wait for. No other thread runs in
    // this test, so system()'s signal juggling has nothing to race.
    const int32_t exitCode = std::system(command.c_str()); // NOLINT(cert-env33-c,concurrency-mt-unsafe)

#ifdef _WIN32
    EXPECT_NE(exitCode, 0);
#else
    ASSERT_NE(exitCode, -1);
    EXPECT_NE(WEXITSTATUS(exitCode), 0);
#endif
}

/// The retired update URL is rewritten when an old config is loaded.
///
/// `update.url` shipped as https://kaiwalens.org/update/latest.json from the
/// commit that introduced it. That address returns 404, and because the key
/// was present in every generated config it shadowed the correct default in
/// app_update_window.cc — so the update check could not succeed on any
/// install. Fixing the template only helps new installs; nothing rewrites an
/// existing config.yml on upgrade, so the value is repaired on load.
///
/// Without the repair in loadConfigFromPath this fails: the dead URL is read
/// straight back out.
TEST(SettingsManagerConfig, RetiredUpdateUrlIsRewrittenOnLoad)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();
    ASSERT_FALSE(originalPath.empty());

    auto stale = generateUniqueTempPath("stale-update-url", ".yml");
    {
        std::ofstream out(stale);
        ASSERT_TRUE(out.is_open());
        out << "version: 2\n"
               "update:\n"
               "  url: \"https://kaiwalens.org/update/latest.json\"\n"
               "  enabled: true\n"
               "  check_on_startup: true\n";
    }

    ASSERT_TRUE(manager.reloadFromFile(stale.string(), false));
    EXPECT_EQ(manager.getString("update.url", ""), "https://kaiwalens.org/downloads/kaiwa_latest.json")
        << "the retired address should have been replaced in memory";

    // And on disk, so the correction survives even if this process never
    // saves settings for any other reason.
    std::ifstream back(stale);
    const std::string onDisk((std::istreambuf_iterator<char>(back)), std::istreambuf_iterator<char>());
    EXPECT_EQ(onDisk.find("update/latest.json"), std::string::npos) << "the dead URL is still in the file";
    EXPECT_NE(onDisk.find("downloads/kaiwa_latest.json"), std::string::npos);

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    std::error_code ec;
    std::filesystem::remove(stale, ec);
}

/// A URL the user chose themselves is left alone: the repair above matches
/// the one retired address exactly rather than overwriting the key.
TEST(SettingsManagerConfig, ADeliberateUpdateUrlSurvivesLoad)
{
    auto &manager = Settings::SettingsManager::get();
    const auto originalPath = manager.getConfigPath();

    auto custom = generateUniqueTempPath("custom-update-url", ".yml");
    {
        std::ofstream out(custom);
        ASSERT_TRUE(out.is_open());
        out << "version: 2\n"
               "update:\n"
               "  url: \"https://example.invalid/my/own/manifest.json\"\n"
               "  enabled: true\n";
    }

    ASSERT_TRUE(manager.reloadFromFile(custom.string(), false));
    EXPECT_EQ(manager.getString("update.url", ""), "https://example.invalid/my/own/manifest.json");

    ASSERT_TRUE(manager.reloadFromFile(originalPath, true));
    std::error_code ec;
    std::filesystem::remove(custom, ec);
}
