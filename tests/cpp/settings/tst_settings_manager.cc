#include <gtest/gtest.h>

#include "settings/manager.hpp"

#include <cstdlib>
#include <filesystem>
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
    std::uniform_int_distribution<int> dist(0, 0xFFFF);
    std::filesystem::path candidate;
    do
    {
        char buffer[64];
        std::snprintf(buffer, sizeof(buffer), "%s-%04x-%04x%s", prefix.c_str(), dist(mt), dist(mt), suffix.c_str());
        candidate = std::filesystem::temp_directory_path() / buffer;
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

TEST(KaiwaCliConfigOption, MissingConfigFails)
{
    const auto cliPath = findCliExecutable();
    ASSERT_FALSE(cliPath.empty()) << "Unable to locate kaiwa_cli executable";

    auto missingConfig = generateUniqueTempPath("missing-cli-config", ".yml");

    const std::string command = quotePath(cliPath) + " --config " + quotePath(missingConfig);
    const int exitCode = std::system(command.c_str());

#ifdef _WIN32
    EXPECT_NE(exitCode, 0);
#else
    ASSERT_NE(exitCode, -1);
    EXPECT_NE(WEXITSTATUS(exitCode), 0);
#endif
}
