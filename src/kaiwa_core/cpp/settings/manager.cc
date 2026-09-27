#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "kaiwa_api.hpp"
#include <chrono>
#include <filesystem>
#include <mutex>
#include <array>
#include <fstream>
#include <sstream>
#include <stdexcept>
#ifndef _WIN32
#include <unistd.h>
#include <limits.h>
#endif
#ifdef _WIN32
#include <windows.h> // NOSONAR — MinGW SDK uses lowercase header names
#include <shlobj.h>  // NOSONAR — MinGW SDK uses lowercase header names
#endif

#define INCBIN_PREFIX settings_
#include "incbin.h"

INCTXT(BasicSettings, "basic_settings.yml");

namespace Settings
{
namespace
{
// The host's places (spec 026 R12). Read by the settings singleton's
// constructor, so they live above it; written once, before first use.
std::mutex pathOverrideMutex;
PathOverrides pathOverrides;

PathOverrides currentPathOverrides()
{
    const std::lock_guard<std::mutex> lock(pathOverrideMutex);
    return pathOverrides;
}
} // namespace

KAIWA_API void setPathOverrides(const PathOverrides &overrides)
{
    const std::lock_guard<std::mutex> lock(pathOverrideMutex);
    pathOverrides = overrides;
}

KAIWA_API PathOverrides getPathOverrides()
{
    return currentPathOverrides();
}

KAIWA_API std::string getResourcesDir()
{
    if (std::string dir = currentPathOverrides().resourcesDir; !dir.empty())
    {
        return dir;
    }
    return SettingsManager::get().getRunningProcessDirectory();
}

KAIWA_API std::string getModelsDir()
{
    if (std::string dir = currentPathOverrides().modelsDir; !dir.empty())
    {
        return dir;
    }
    return SettingsManager::get().getRunningProcessDirectory() + "/models";
}

KAIWA_API std::string getStatePath(const std::string &file)
{
    const std::string dir = currentPathOverrides().stateDir;
    return dir.empty() ? file : (std::filesystem::path(dir) / file).string();
}

KAIWA_API std::string resolveShippedFile(const std::string &path)
{
    namespace fs = std::filesystem;
    const fs::path given(path);
    if (path.empty() || given.is_absolute())
    {
        return path;
    }
    // No host places (Windows): as given, relative to the working directory
    // as it always was. Made absolute here it would carry the executable's
    // folder in the ANSI code page into callers that read UTF-8 - and the
    // per-user install folder holds the user's name, Cyrillic as often as not.
    if (const PathOverrides places = currentPathOverrides();
        places.appDir.empty() && places.modelsDir.empty() && places.resourcesDir.empty())
    {
        return path;
    }
    std::error_code ec;
    fs::path downloaded;
    if (!given.empty() && *given.begin() == "models")
    {
        downloaded = fs::path(getModelsDir()) / given.lexically_relative("models");
    }
    else
    {
        downloaded = fs::path(SettingsManager::get().getAppDir()) / given;
    }
    if (fs::exists(downloaded, ec))
    {
        return downloaded.string();
    }
    return (fs::path(getResourcesDir()) / given).string();
}

SettingsManager &SettingsManager::get()
{
    static SettingsManager instance; // NOSONAR(S6018) Meyer's singleton required for DLL-exported class lazy init
    return instance;
}

namespace
{
YAML::Node loadDefaultSettingsTemplate()
{
    return YAML::Load(settings_BasicSettingsData);
}

/// Add missing defaults and replace structurally incompatible values.
///
/// A syntactically valid but incomplete YAML file must not be allowed to
/// reach the older strongly-typed accessors (getDictDir(), getDictFile(),
/// etc.): those accessors predate the generic fallback-aware API and throw
/// when a required key is absent.  Merging instead of replacing preserves
/// every valid user choice and also makes newly introduced settings appear
/// in existing installations.
bool mergeMissingDefaults(YAML::Node target, const YAML::Node &defaults)
{
    bool changed = false;
    for (const auto &entry : defaults)
    {
        const std::string key = entry.first.as<std::string>();
        const YAML::Node defaultValue = entry.second;
        YAML::Node currentValue = target[key];

        if (!currentValue || currentValue.IsNull())
        {
            target[key] = YAML::Clone(defaultValue);
            changed = true;
            continue;
        }

        if (defaultValue.IsMap())
        {
            if (!currentValue.IsMap())
            {
                target[key] = YAML::Clone(defaultValue);
                changed = true;
            }
            else
            {
                changed = mergeMissingDefaults(currentValue, defaultValue) || changed;
            }
        }
        else if ((defaultValue.IsSequence() && !currentValue.IsSequence()) ||
                 (defaultValue.IsScalar() && !currentValue.IsScalar()))
        {
            target[key] = YAML::Clone(defaultValue);
            changed = true;
        }
    }
    return changed;
}

/// Write @p node to @p path without ever leaving the file half-written.
///
/// Opening the real file with the default truncating mode destroys the old
/// contents before a byte of the new ones is written, so a crash, a full
/// disk or a killed process between those two moments leaves an empty or
/// partial config — and the next launch, finding unparseable YAML, replaces
/// it with defaults. That is how a settings file is silently lost (#F06).
///
/// Writing a sibling temporary and renaming it over the original closes the
/// window: rename is atomic on both platforms we build for, so the file on
/// disk is either entirely the old settings or entirely the new ones.
bool writeConfigAtomically(const std::string &path, const YAML::Node &node)
{
    namespace fs = std::filesystem;
    const fs::path target = fs::path(path);
    fs::path temp = target;
    temp += ".tmp";

    try
    {
        {
            std::ofstream fout(temp, std::ios::binary | std::ios::trunc);
            if (!fout.is_open())
            {
                LOG_DEBUG("Failed to open {} for writing.\n", temp.string());
                return false;
            }
            fout << node;
            fout.flush();
            if (!fout)
            {
                LOG_DEBUG("Failed while writing {}.\n", temp.string());
                fout.close();
                std::error_code ignored;
                fs::remove(temp, ignored);
                return false;
            }
        } // closed here: the rename must not race the stream's own flush

        std::error_code ec;
        fs::rename(temp, target, ec);
        if (ec)
        {
            LOG_DEBUG("Failed to replace {}: {}\n", target.string(), ec.message());
            std::error_code ignored;
            fs::remove(temp, ignored);
            return false;
        }
        return true;
    }
    catch (const std::exception &e)
    {
        LOG_DEBUG("An error occurred while saving settings: {}\n", e.what());
        std::error_code ignored;
        fs::remove(temp, ignored);
        return false;
    }
}
} // namespace

SettingsManager::SettingsManager()
{
    const std::string defaultSettingsFileName = "config.yml";
    const std::string procDir(getRunningProcessDirectory());
    // A host that keeps its settings elsewhere (a Linux package's XDG
    // config folder) is read from the start: nothing is created beside a
    // read-only executable first.
    const std::string configured = currentPathOverrides().configFile;
    const std::string initialPath = !configured.empty() ? configured
                                    : procDir.empty()   ? defaultSettingsFileName
                                                        : procDir + "/" + defaultSettingsFileName;

    if (!loadConfigFromPath(initialPath, true))
    {
        LOG_DEBUG("Failed to initialize settings from {}\n", initialPath);
    }
}

bool SettingsManager::save()
{
    if (!wasChanged)
    {
        LOG_DEBUG("Nothing to save\n");
        return true;
    }

    LOG_DEBUG("Saving settings\n");
    if (!writeConfigAtomically(configPath_, config_))
    {
        return false;
    }

    // Only now: leaving this set after a successful save made every
    // subsequent save() rewrite the file whether anything had changed or
    // not, and made wasChanged useless as the "is there unsaved work"
    // signal it is named for (#F06).
    wasChanged = false;
    return true;
}

namespace
{
/// Read one dictionary entry. The caller must already hold configMutex.
DictionaryEntry readDictionaryEntry(const YAML::Node &config, const std::string &dictionaryName)
{
    DictionaryEntry entry;
    if (!config["dictionaries"][dictionaryName])
    {
        return entry;
    }

    const YAML::Node &node = config["dictionaries"][dictionaryName];
    entry.name = dictionaryName;
    entry.enabled = node["enabled"].as<bool>();
    entry.last_update = node["last_update"].as<time_t>();
    for (const auto &it : node["urls"])
    {
        entry.urls.push_back(it.as<std::string>());
    }
    return entry;
}
} // namespace

DictionaryEntry SettingsManager::getDictionarySettings(const std::string &dictionaryName) const
{
    std::shared_lock lock(configMutex);
    return readDictionaryEntry(config_, dictionaryName);
}

bool SettingsManager::setDictionarySettings(const std::string &dictionaryName, const DictionaryEntry &entry)
{
    std::unique_lock lock(configMutex);
    if (config_["dictionaries"][dictionaryName])
    {
        config_["dictionaries"][dictionaryName]["enabled"] = entry.enabled;
        config_["dictionaries"][dictionaryName]["last_update"] = entry.last_update;
        wasChanged = true;
        return save();
    }
    LOG_DEBUG("Failed to update dictionary {} configuration.\n", dictionaryName);
    return false;
}

RomanizationEntry SettingsManager::getRomanizationSettings() const
{
    RomanizationEntry entry;
    std::shared_lock lock(configMutex);
    if (!config_["romanization"])
    {
        return entry;
    }
    entry.mode = config_["romanization"]["mode"].as<std::string>();
    return entry;
}

std::vector<DictionaryEntry> SettingsManager::getDictionaries() const
{
    std::vector<DictionaryEntry> dictionaries;
    std::shared_lock lock(configMutex);
    const YAML::Node &node = config_["dictionaries"];
    for (const auto &dictIt : node)
    {
        // readDictionaryEntry, not getDictionarySettings: the latter takes
        // configMutex, and we already hold it. Recursively acquiring a
        // std::shared_mutex in shared mode is undefined behaviour, and
        // deadlocks for real as soon as a writer is queued between the two
        // acquisitions — most implementations block new readers to stop
        // writers starving. Found while fixing #F06, not part of it.
        dictionaries.push_back(readDictionaryEntry(config_, dictIt.first.as<std::string>()));
    }
    return dictionaries;
}

int SettingsManager::getLoggingLevelSettings() const
{
    std::shared_lock lock(configMutex);
    const auto &level = config_["log_level"].as<std::string>();
    if (level == "debug")
    {
        return 2;
    }
    else if (level == "warning")
    {
        return 1;
    }
    else if (level == "info")
    {
        return 0;
    }

    LOG_DEBUG("Unknown log level: {}\n", level);
    LOG_DEBUG("Setting log level to info\n");
    return 0;
}

int SettingsManager::getLoggingTypeSettings() const
{
    std::shared_lock lock(configMutex);
    const auto &type = config_["log_type"].as<std::string>();
    if (type == "file")
    {
        return 1;
    }
    else if (type == "console")
    {
        return 0;
    }

    LOG_DEBUG("Unknown log type: {}\n", type);
    LOG_DEBUG("Setting log type to console\n");
    return 0;
}

int SettingsManager::getConfigVersion() const
{
    std::shared_lock lock(configMutex);
    return config_["version"].as<int>();
}

std::string SettingsManager::getAppKey() const
{
    std::shared_lock lock(configMutex);
    return config_["app_key"].as<std::string>();
}

std::string SettingsManager::getAppDir() const
{
    if (std::string dir = currentPathOverrides().appDir; !dir.empty())
    {
        return dir;
    }
#ifdef _WIN32
    // The directory holding the running executable is authoritative: an
    // instance uses the data that sits beside it. Correct for the per-user
    // {userappdata} install, for a portable copy, and in the build tree.
    //
    // Deliberately *not* the installer's registry entry first (issue #312).
    // That entry is keyed on the AppId, which is fixed for the product, so a
    // second install — a test build, another version, a portable copy —
    // rewrites InstallLocation for every other copy on the machine. The other
    // copies then resolve their data directory to somewhere they never chose,
    // and because getMainDatabasePath() calls SHCreateDirectoryEx on the
    // result, they create an empty database there and report no dictionaries
    // rather than reporting an error. Uninstalling one copy removes the shared
    // key and breaks the rest the same way.
    if (std::string procDir = getRunningProcessDirectory(); !procDir.empty())
    {
        return procDir;
    }

    // Only when the executable path is unavailable, fall back to the recorded
    // install location — and only if it still exists, so a stale entry left by
    // a removed install cannot silently redirect us into nothing.
    if (const std::string key = getAppKey(); !key.empty())
    {
        const std::string registered = getInstallationPathFromRegistry(key);
        std::error_code existsEc;
        if (!registered.empty() && std::filesystem::exists(registered, existsEc))
        {
            return registered;
        }
        if (!registered.empty())
        {
            LOG_DEBUG("Ignoring recorded install location '{}': it no longer exists\n", registered);
        }
    }
    return {};
#else
    return getRunningProcessDirectory();
#endif
}

std::string SettingsManager::getDictDir() const
{
    std::shared_lock lock(configMutex);
    return config_["dict_dir"].as<std::string>();
}

std::string SettingsManager::getDictFile() const
{
    std::shared_lock lock(configMutex);
    return config_["dict_file"].as<std::string>();
}

bool SettingsManager::reloadFromFile(const std::string &path, bool createIfMissing)
{
    return loadConfigFromPath(path, createIfMissing);
}

std::string SettingsManager::getConfigPath() const
{
    std::shared_lock lock(configMutex);
    return configPath_;
}

std::string SettingsManager::getInstallationPathFromRegistry([[maybe_unused]] const std::string &appKey) const
{
    std::string path;
#ifdef _WIN32
    HKEY hKey;
    auto subkey =
        std::format(R"(SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{{{}}}}}_is1)", appKey);
    LOG_DEBUG("Looking for installation path in {}\n", subkey);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
        if (DWORD dataSize;
            RegQueryValueExA(hKey, "InstallLocation", nullptr, nullptr, nullptr, &dataSize) == ERROR_SUCCESS)
        {
            std::vector<char> data(dataSize);
            if (RegQueryValueExA(hKey, "InstallLocation", nullptr, nullptr, reinterpret_cast<LPBYTE>(data.data()),
                                 &dataSize) == ERROR_SUCCESS)
            {
                path = data.data();
            }
        }
        RegCloseKey(hKey);
    }
#endif
    return path;
}

std::string SettingsManager::getRunningProcessDirectory() const
{
#ifdef _WIN32
    std::vector<char> buffer(MAX_PATH);
    if (DWORD length = GetModuleFileNameA(nullptr, &buffer[0], buffer.size()); length == 0 || length == buffer.size())
    {
        // Handle error
        return std::string();
    }

    std::string fullPath(&buffer[0]);
    if (size_t lastIndex = fullPath.find_last_of("\\"); lastIndex != std::string::npos)
    {
        return fullPath.substr(0, lastIndex);
    }
#endif
#ifndef _WIN32
    std::array<char, PATH_MAX> pathBuffer{};
    ssize_t length = ::readlink("/proc/self/exe", pathBuffer.data(), pathBuffer.size() - 1);
    if (length > 0)
    {
        pathBuffer[length] = '\0';
        std::filesystem::path fullPath(pathBuffer.data());
        return fullPath.parent_path().string();
    }
#endif
    return std::string();
}

KAIWA_API std::vector<std::string> getDictionaryUrls(const std::string &dictionaryName)
{
    std::vector<std::string> urls;
    auto options = Settings::SettingsManager::get().getDictionarySettings(dictionaryName);
    for (const auto &it : options.urls)
    {
        urls.push_back(it);
    }
    return urls;
}

KAIWA_API std::vector<std::string> getDictionaryNames()
{
    auto dictionaries = Settings::SettingsManager::get().getDictionaries();
    std::vector<std::string> names;
    for (const auto &it : dictionaries)
    {
        names.push_back(it.name);
    }
    return names;
}

KAIWA_API bool isDictionaryEnabled(const std::string &dictionaryName)
{
    auto options = Settings::SettingsManager::get().getDictionarySettings(dictionaryName);
    return options.enabled;
}

KAIWA_API void setDictionaryEnabled(const std::string &dictionaryName, bool enabled)
{
    auto dictOptions = Settings::SettingsManager::get().getDictionarySettings(dictionaryName);
    dictOptions.enabled = enabled;
    LOG_DEBUG("Setting dictionary {} enabled: {}\n", dictionaryName, enabled);
    Settings::SettingsManager::get().setDictionarySettings(dictionaryName, dictOptions);
}

KAIWA_API time_t getDictionaryLastUpdate(const std::string &dictionaryName)
{
    auto options = Settings::SettingsManager::get().getDictionarySettings(dictionaryName);
    return options.last_update;
}

KAIWA_API bool setDictionaryLastUpdate(const std::string &dictionaryName, time_t updateTime)
{
    auto dictOptions = Settings::SettingsManager::get().getDictionarySettings(dictionaryName);
    dictOptions.last_update = updateTime;
    LOG_DEBUG("Setting dictionary {} last update time: {}\n", dictionaryName, updateTime);
    return Settings::SettingsManager::get().setDictionarySettings(dictionaryName, dictOptions);
}

KAIWA_API std::string getRomanizationMode()
{
    auto options = Settings::SettingsManager::get().getRomanizationSettings();
    return options.mode;
}

/** Resolve the base directory path for dictionary files.
 *  Combines appDir and dictDir according to absolute/relative rules. */
[[nodiscard]] static std::filesystem::path resolveBasePath(const std::string &appDir, const std::string &dictDir)
{
    if (!dictDir.empty())
    {
        std::filesystem::path configuredDir(dictDir);
        if (configuredDir.is_absolute())
        {
            return configuredDir;
        }
        if (!appDir.empty())
        {
            return std::filesystem::path(appDir) / configuredDir;
        }
        return configuredDir;
    }
    if (!appDir.empty())
    {
        return std::filesystem::path(appDir);
    }
    return {};
}

/**
 * @brief Absolute path to the corpus, creating its directory if needed.
 *
 * Reads like a getter and is used like one — the settings window prints it
 * every frame — but it creates directories and logs. That has now produced
 * two separate "the app is hung" reports: once from the idle first-run check
 * (#337) and again with the settings window open, where it ran twice per
 * frame and burned a core.
 *
 * So the work is memoised on the three settings it derives from. Repeat calls
 * cost three string reads and a compare. Caching the result alone would be
 * wrong: dict_dir and dict_file are user-editable at runtime, and a stale
 * path would keep pointing at a location the user has moved away from.
 */
namespace
{
// Host-supplied paths (#370). Guarded by their own mutex: written once
// during initialization, read from every thread that opens a database.
std::mutex overrideMutex;
std::string corpusPathOverride;
std::string userDatabaseDirOverride;
} // namespace

KAIWA_API void setDatabasePathOverrides(const std::string &corpusPath, const std::string &userDatabaseDir)
{
    const std::lock_guard<std::mutex> lock(overrideMutex);
    corpusPathOverride = corpusPath;
    userDatabaseDirOverride = userDatabaseDir;
}

KAIWA_API std::string getMainDatabasePath()
{
    {
        // Ahead of the memo below: an override is the whole answer.
        const std::lock_guard<std::mutex> lock(overrideMutex);
        if (!corpusPathOverride.empty())
        {
            return corpusPathOverride;
        }
    }

    const std::string MAIN_DATABASE_FILENAME = "corpus.db3";

    std::string appDir(Settings::SettingsManager::get().getAppDir());
    std::string dictDir(Settings::SettingsManager::get().getDictDir());
    std::string dictFileName(Settings::SettingsManager::get().getDictFile());
    std::string defaultDictFileName(MAIN_DATABASE_FILENAME);

    // Guards the memo below. Static rather than a member because this is a
    // free function over the settings singleton, and recursive calls are not
    // possible: nothing below re-enters it.
    static std::mutex pathCacheMutex;
    static bool pathCacheValid = false;
    static std::string cachedAppDir;
    static std::string cachedDictDir;
    static std::string cachedDictFile;
    static std::string cachedPath;

    {
        std::lock_guard<std::mutex> lock(pathCacheMutex);
        if (pathCacheValid && cachedAppDir == appDir && cachedDictDir == dictDir && cachedDictFile == dictFileName)
        {
            return cachedPath;
        }
    }

    const auto memoise = [&](const std::string &result)
    {
        std::lock_guard<std::mutex> lock(pathCacheMutex);
        cachedAppDir = appDir;
        cachedDictDir = dictDir;
        cachedDictFile = dictFileName;
        cachedPath = result;
        pathCacheValid = true;
        return result;
    };

    std::filesystem::path basePath = resolveBasePath(appDir, dictDir);

    if (!basePath.empty())
    {
#ifdef _WIN32
        SHCreateDirectoryExA(nullptr, basePath.string().c_str(), nullptr);
#else
        std::error_code dirEc;
        std::filesystem::create_directories(basePath, dirEc);
        if (dirEc)
        {
            LOG_DEBUG("Failed to create dictionary directory {}: {}\n", basePath.string(), dirEc.message());
        }
#endif
    }

    std::filesystem::path resultPath;

    if (!dictFileName.empty())
    {
        std::filesystem::path filePath(dictFileName);
        if (filePath.is_absolute())
        {
            resultPath = filePath;
        }
        else if (!basePath.empty())
        {
            resultPath = basePath / filePath;
        }
        else
        {
            resultPath = filePath;
        }
    }
    else if (!basePath.empty())
    {
        resultPath = basePath / defaultDictFileName;
    }

    if (resultPath.empty())
    {
        LOG_DEBUG("Full path is empty, using default\n");
        return memoise(MAIN_DATABASE_FILENAME);
    }

    if (auto parentPath = resultPath.parent_path(); !parentPath.empty())
    {
        std::error_code parentEc;
        std::filesystem::create_directories(parentPath, parentEc);
        if (parentEc)
        {
            LOG_DEBUG("Failed to create directory for {}: {}\n", resultPath.string(), parentEc.message());
        }
    }

    LOG_DEBUG("Full path: {}\n", resultPath.string());
    return memoise(resultPath.string());
}

[[nodiscard]] KAIWA_API std::string getUserDatabasePath()
{
    const std::string USER_DATABASE_FILENAME = "userdict.db3";

    {
        const std::lock_guard<std::mutex> lock(overrideMutex);
        if (!userDatabaseDirOverride.empty())
        {
            return (std::filesystem::path(userDatabaseDirOverride) / USER_DATABASE_FILENAME).string();
        }
    }

    std::string appDir(Settings::SettingsManager::get().getAppDir());
    std::string dictDir(Settings::SettingsManager::get().getDictDir());
    std::string defaultDictFileName(USER_DATABASE_FILENAME);

    std::filesystem::path basePath;

    if (!dictDir.empty())
    {
        std::filesystem::path configuredDir(dictDir);
        if (configuredDir.is_absolute())
        {
            basePath = configuredDir;
        }
        else if (!appDir.empty())
        {
            basePath = std::filesystem::path(appDir) / configuredDir;
        }
        else
        {
            basePath = configuredDir;
        }
    }
    else if (!appDir.empty())
    {
        basePath = std::filesystem::path(appDir);
    }

    std::filesystem::path resultPath;

    if (!basePath.empty())
    {
        std::error_code dirEc;
        std::filesystem::create_directories(basePath, dirEc);
        if (dirEc)
        {
            LOG_DEBUG("Failed to create user dictionary directory {}: {}\n", basePath.string(), dirEc.message());
        }
        resultPath = basePath / USER_DATABASE_FILENAME;
    }

    if (resultPath.empty())
    {
        resultPath = USER_DATABASE_FILENAME;
    }

    if (auto parentPath = resultPath.parent_path(); !parentPath.empty())
    {
        std::error_code parentEc;
        std::filesystem::create_directories(parentPath, parentEc);
        if (parentEc)
        {
            LOG_DEBUG("Failed to create directory for {}: {}\n", resultPath.string(), parentEc.message());
        }
    }

    return resultPath.string();
}

} // namespace Settings

namespace
{
template <typename T> void readYamlField(const YAML::Node &node, const char *key, T &out)
{
    if (const auto &field = node[key])
    {
        out = field.as<T>();
    }
}
} // anonymous namespace

namespace Settings
{
// ──────── Anki Settings ────────

AnkiSettings SettingsManager::getAnkiSettings() const
{
    AnkiSettings s;
    std::shared_lock lock(configMutex);
    const auto &anki = config_["anki"];
    if (!anki)
    {
        return s;
    }

    readYamlField(anki, "host", s.host);
    readYamlField(anki, "port", s.port);
    readYamlField(anki, "timeout_ms", s.timeoutMs);
    // One pair for everything (#393): the keys Settings > Flashcards edits.
    if (const auto &save = anki["save"])
    {
        readYamlField(save, "deck", s.deck);
        readYamlField(save, "model", s.model);
    }
    readYamlField(anki, "tag_prefix", s.tagPrefix);
    readYamlField(anki, "auto_tag_jlpt", s.autoTagJlpt);
    readYamlField(anki, "auto_tag_pos", s.autoTagPos);

    if (const auto &fm = anki["field_mapping"])
    {
        readYamlField(fm, "surface", s.fieldMapping.surface);
        readYamlField(fm, "reading", s.fieldMapping.reading);
        readYamlField(fm, "meaning", s.fieldMapping.meaning);
        readYamlField(fm, "example_ja", s.fieldMapping.exampleJa);
        readYamlField(fm, "example_en", s.fieldMapping.exampleEn);
    }

    if (const auto &game = anki["game"])
    {
        readYamlField(game, "source_deck", s.game.sourceDeck);
        readYamlField(game, "source_tag", s.game.sourceTag);
        readYamlField(game, "session_limit", s.game.sessionLimit);
        readYamlField(game, "include_new", s.game.includeNew);
    }

    return s;
}

bool SettingsManager::setAnkiSettings(const AnkiSettings &settings)
{
    std::unique_lock lock(configMutex);
    config_["anki"]["host"] = settings.host;
    config_["anki"]["port"] = settings.port;
    config_["anki"]["timeout_ms"] = settings.timeoutMs;
    config_["anki"]["save"]["deck"] = settings.deck;
    config_["anki"]["save"]["model"] = settings.model;
    config_["anki"]["tag_prefix"] = settings.tagPrefix;
    config_["anki"]["auto_tag_jlpt"] = settings.autoTagJlpt;
    config_["anki"]["auto_tag_pos"] = settings.autoTagPos;

    config_["anki"]["field_mapping"]["surface"] = settings.fieldMapping.surface;
    config_["anki"]["field_mapping"]["reading"] = settings.fieldMapping.reading;
    config_["anki"]["field_mapping"]["meaning"] = settings.fieldMapping.meaning;
    config_["anki"]["field_mapping"]["example_ja"] = settings.fieldMapping.exampleJa;
    config_["anki"]["field_mapping"]["example_en"] = settings.fieldMapping.exampleEn;

    config_["anki"]["game"]["source_deck"] = settings.game.sourceDeck;
    config_["anki"]["game"]["source_tag"] = settings.game.sourceTag;
    config_["anki"]["game"]["session_limit"] = settings.game.sessionLimit;
    config_["anki"]["game"]["include_new"] = settings.game.includeNew;

    wasChanged = true;
    return save();
}

bool SettingsManager::isDictionaryLicenceAccepted() const
{
    std::shared_lock lock(configMutex);
    const auto &dictionaries = config_["dictionaries_consent"];
    if (!dictionaries || !dictionaries["licence_accepted"])
    {
        return false;
    }
    return dictionaries["licence_accepted"].as<bool>();
}

void SettingsManager::setDictionaryLicenceAccepted(bool accepted)
{
    std::unique_lock lock(configMutex);
    config_["dictionaries_consent"]["licence_accepted"] = accepted;
    wasChanged = true;
}

std::string SettingsManager::getUiTheme() const
{
    std::shared_lock lock(configMutex);
    const auto &ui = config_["ui"];
    if (!ui || !ui["theme"])
    {
        return "light";
    }
    const auto theme = ui["theme"].as<std::string>();
    // An unrecognised value is a config typo, not a request for something we
    // do not have: fall back to the default rather than to whatever the
    // caller's enum maps an unknown string onto.
    return (theme == "dark" || theme == "light") ? theme : std::string("light");
}

void SettingsManager::setUiTheme(const std::string &theme)
{
    std::unique_lock lock(configMutex);
    config_["ui"]["theme"] = theme;
    wasChanged = true;
}

KotobaBattleSettings SettingsManager::getKotobaBattleSettings() const
{
    std::shared_lock lock(configMutex);
    KotobaBattleSettings s;
    const auto &kb = config_["kotoba_battle"];
    if (!kb)
    {
        return s;
    }
    try
    {
        if (kb["word_source"])
        {
            s.wordSource = kb["word_source"].as<std::string>();
        }
        if (kb["jlpt_filter"])
        {
            s.jlptFilter = kb["jlpt_filter"].as<std::string>();
        }
        if (kb["deck_filter"])
        {
            s.deckFilter = kb["deck_filter"].as<std::string>();
        }
        if (kb["pos_filter"])
        {
            s.posFilter = kb["pos_filter"].as<int>();
        }
        if (kb["exclude_loan_words"])
        {
            s.excludeLoanWords = kb["exclude_loan_words"].as<bool>();
        }
        if (kb["word_len_min"])
        {
            s.wordLenMin = kb["word_len_min"].as<int>();
        }
        if (kb["word_len_max"])
        {
            s.wordLenMax = kb["word_len_max"].as<int>();
        }
        if (kb["kanji_duel_prompt"])
        {
            s.kanjiDuelPrompt = kb["kanji_duel_prompt"].as<int>();
        }
        if (kb["kanji_forge_place"])
        {
            s.kanjiForgePlace = kb["kanji_forge_place"].as<int>();
        }
        if (kb["lesson_from"])
        {
            s.lessonFrom = kb["lesson_from"].as<int>();
        }
        if (kb["lesson_to"])
        {
            s.lessonTo = kb["lesson_to"].as<int>();
        }
        if (kb["min_review_count"])
        {
            s.minReviewCount = kb["min_review_count"].as<int>();
        }
    }
    catch (const YAML::Exception &e)
    {
        // Malformed or missing YAML node; return default KotobaBattleSettings
        (void)e;
    }
    return s;
}

bool SettingsManager::setKotobaBattleSettings(const KotobaBattleSettings &s)
{
    std::unique_lock lock(configMutex);
    config_["kotoba_battle"]["word_source"] = s.wordSource;
    config_["kotoba_battle"]["jlpt_filter"] = s.jlptFilter;
    config_["kotoba_battle"]["deck_filter"] = s.deckFilter;
    config_["kotoba_battle"]["pos_filter"] = s.posFilter;
    config_["kotoba_battle"]["exclude_loan_words"] = s.excludeLoanWords;
    config_["kotoba_battle"]["word_len_min"] = s.wordLenMin;
    config_["kotoba_battle"]["word_len_max"] = s.wordLenMax;
    config_["kotoba_battle"]["min_review_count"] = s.minReviewCount;
    config_["kotoba_battle"]["kanji_duel_prompt"] = s.kanjiDuelPrompt;
    config_["kotoba_battle"]["kanji_forge_place"] = s.kanjiForgePlace;
    config_["kotoba_battle"]["lesson_from"] = s.lessonFrom;
    config_["kotoba_battle"]["lesson_to"] = s.lessonTo;
    wasChanged = true;
    return save();
}

bool SettingsManager::loadConfigFromPath(const std::string &path, bool createIfMissing)
{
    YAML::Node loadedConfig;
    try
    {
        loadedConfig = YAML::LoadFile(path);
    }
    catch (const YAML::Exception &e)
    {
        if (!createIfMissing)
        {
            LOG_DEBUG("Error loading {}: {}\n", path, e.what());
            return false;
        }

        loadedConfig = loadDefaultSettingsTemplate();
        LOG_DEBUG("Error loading {}: {}, recreating\n", path, e.what());

        // Keep whatever was there before replacing it with defaults.
        //
        // This branch also runs when the file simply does not exist yet, so
        // it is not necessarily a disaster — but when it IS a disaster, the
        // user's entire configuration is about to be overwritten because we
        // could not parse it. A single mistyped line in a hand-edited file
        // used to mean the rest was gone with no way back (#F06). The copy
        // is timestamped so a second bad launch cannot clobber the first
        // one's evidence.
        {
            namespace fs = std::filesystem;
            std::error_code ec;
            if (fs::exists(fs::path(path), ec) && !ec)
            {
                const auto stamp = std::chrono::duration_cast<std::chrono::seconds>(
                                       std::chrono::system_clock::now().time_since_epoch())
                                       .count();
                fs::path damaged = fs::path(path);
                damaged += ".damaged-" + std::to_string(stamp);
                std::error_code renameError;
                fs::rename(fs::path(path), damaged, renameError);
                if (renameError)
                {
                    LOG_DEBUG("Could not preserve the unreadable settings file: {}\n", renameError.message());
                }
                else
                {
                    LOG_INFO("Settings at {} could not be read; the previous file is kept as {}\n", path,
                             damaged.string());
                }
            }
        }

        if (!writeConfigAtomically(path, loadedConfig))
        {
            return false;
        }
    }

    try
    {
        const auto defaultConfig = loadDefaultSettingsTemplate();
        bool repaired = false;
        if (!loadedConfig.IsMap())
        {
            loadedConfig = YAML::Clone(defaultConfig);
            repaired = true;
        }
        else
        {
            repaired = mergeMissingDefaults(loadedConfig, defaultConfig);
        }

        if (loadedConfig["version"] && defaultConfig["version"])
        {
            const auto currentVersion = loadedConfig["version"].as<int>();
            const auto builtinVersion = defaultConfig["version"].as<int>();
            if (builtinVersion > currentVersion)
            {
                LOG_DEBUG("Settings file has to be updated\n");
            }
        }

        // Repair a settings key that has pointed at a dead URL since it was
        // introduced.
        //
        // `update.url` shipped as https://kaiwalens.org/update/latest.json,
        // which returns 404 and always has; the correct manifest is at
        // /downloads/kaiwa_latest.json. Because the value was present in
        // every generated config, it shadowed the correct default in
        // app_update_window.cc and the application's update check could
        // never succeed on any install.
        //
        // Fixing the template alone only helps new installs — an existing
        // config.yml keeps the dead value forever, since nothing rewrites
        // settings on upgrade. So the stale value is replaced here, matched
        // exactly so that a URL the user chose deliberately is left alone.
        if (loadedConfig["update"] && loadedConfig["update"]["url"])
        {
            constexpr const char *kDeadUpdateUrl = "https://kaiwalens.org/update/latest.json";
            if (loadedConfig["update"]["url"].as<std::string>() == kDeadUpdateUrl)
            {
                const auto fixed = defaultConfig["update"] && defaultConfig["update"]["url"]
                                       ? defaultConfig["update"]["url"].as<std::string>()
                                       : std::string("https://kaiwalens.org/downloads/kaiwa_latest.json");
                loadedConfig["update"]["url"] = fixed;
                repaired = true;
                LOG_INFO("Settings: update.url pointed at a retired address; corrected to {}\n", fixed);
            }
        }

        if (repaired)
        {
            LOG_INFO("Settings at {} were incomplete; restored missing defaults\n", path);
            if (!writeConfigAtomically(path, loadedConfig))
            {
                return false;
            }
        }
    }
    catch (const YAML::Exception &versionError)
    {
        LOG_DEBUG("Failed to validate settings version for {}: {}\n", path, versionError.what());
    }

    {
        std::unique_lock lock(configMutex);
        config_ = loadedConfig;
        configPath_ = path;
        wasChanged = false;
    }

    return true;
}

// -----------------------------------------------------------------------
// Generic value accessors (dot-notation key navigation)
// -----------------------------------------------------------------------

namespace
{
/// Navigate a YAML::Node tree using dot-separated keys.
/// E.g. "ocr.paddleocr.det_model" → config_["ocr"]["paddleocr"]["det_model"]
YAML::Node resolveKey(const YAML::Node &root, const std::string &key)
{
    YAML::Node node = YAML::Clone(root);
    std::istringstream stream(key);
    std::string part;
    while (std::getline(stream, part, '.'))
    {
        if (!node.IsMap() || !node[part])
        {
            return YAML::Node();
        }
        node = node[part];
    }
    return node;
}

/// Navigate a mutable YAML::Node tree, creating intermediate maps as needed.
YAML::Node resolveOrCreateKey(const YAML::Node &root, const std::string &key)
{
    YAML::Node node = root;
    std::istringstream stream(key);
    std::string part;
    while (std::getline(stream, part, '.'))
    {
        if (!node.IsMap())
        {
            node = YAML::Node(YAML::NodeType::Map);
        }
        if (!node[part])
        {
            node[part] = YAML::Node(YAML::NodeType::Map);
        }
        // YAML::Node::operator= mutates the node that the handle refers to;
        // it does not rebind the handle.  Using it here used to replace the
        // root config with each child while walking a dotted key.  reset()
        // is yaml-cpp's explicit handle-rebinding operation.
        node.reset(node[part]);
    }
    return node;
}
} // namespace

std::vector<std::string> SettingsManager::getStringList(const std::string &key) const
{
    std::shared_lock lock(configMutex);
    std::vector<std::string> values;
    try
    {
        auto node = resolveKey(config_, key);
        if (!node.IsDefined() || node.IsNull())
        {
            return values;
        }
        // A lone scalar counts as a one-element list: someone writing a
        // single entry by hand will write it without the dash, and
        // refusing that would be a silent no-op rather than a setting.
        if (node.IsScalar())
        {
            values.push_back(node.as<std::string>());
            return values;
        }
        if (node.IsSequence())
        {
            for (const auto &item : node)
            {
                if (item.IsScalar())
                {
                    values.push_back(item.as<std::string>());
                }
            }
        }
    }
    catch (const YAML::Exception &e)
    {
        // Absent, or not a list of scalars. An empty result, which callers
        // read as not configured.
        (void)e;
    }
    return values;
}

std::string SettingsManager::getString(const std::string &key, const std::string &defaultValue) const
{
    std::shared_lock lock(configMutex);
    try
    {
        auto node = resolveKey(config_, key);
        if (node.IsDefined() && !node.IsNull())
        {
            return node.as<std::string>();
        }
    }
    catch (const YAML::Exception &e)
    {
        // Key absent or not convertible to string; fall through to defaultValue
        (void)e;
    }
    return defaultValue;
}

int SettingsManager::getInt(const std::string &key, int defaultValue) const
{
    std::shared_lock lock(configMutex);
    try
    {
        auto node = resolveKey(config_, key);
        if (node.IsDefined() && !node.IsNull())
        {
            return node.as<int>();
        }
    }
    catch (const YAML::Exception &e)
    {
        // Key absent or not convertible to int; fall through to defaultValue
        (void)e;
    }
    return defaultValue;
}

bool SettingsManager::getBool(const std::string &key, bool defaultValue) const
{
    std::shared_lock lock(configMutex);
    try
    {
        auto node = resolveKey(config_, key);
        if (node.IsDefined() && !node.IsNull())
        {
            return node.as<bool>();
        }
    }
    catch (const YAML::Exception &e)
    {
        // Key absent or not convertible to bool; fall through to defaultValue
        (void)e;
    }
    return defaultValue;
}

float SettingsManager::getFloat(const std::string &key, float defaultValue) const
{
    std::shared_lock lock(configMutex);
    try
    {
        auto node = resolveKey(config_, key);
        if (node.IsDefined() && !node.IsNull())
        {
            return node.as<float>();
        }
    }
    catch (const YAML::Exception &e)
    {
        // Key absent or not convertible to float; fall through to defaultValue
        (void)e;
    }
    return defaultValue;
}

void SettingsManager::setFloat(const std::string &key, float value)
{
    std::unique_lock lock(configMutex);
    try
    {
        auto node = resolveOrCreateKey(config_, key);
        node = static_cast<double>(value);
        wasChanged = true;
    }
    catch (const YAML::Exception &e)
    {
        // Invalid key path; silently ignore to keep caller simple
        (void)e;
    }
}

void SettingsManager::setInt(const std::string &key, int value)
{
    std::unique_lock lock(configMutex);
    try
    {
        auto node = resolveOrCreateKey(config_, key);
        node = value;
        wasChanged = true;
    }
    catch (const YAML::Exception &e)
    {
        // Invalid key path; silently ignore to keep caller simple
        (void)e;
    }
}

void SettingsManager::setString(const std::string &key, const std::string &value)
{
    std::unique_lock lock(configMutex);
    try
    {
        auto node = resolveOrCreateKey(config_, key);
        node = value;
        wasChanged = true;
    }
    catch (const YAML::Exception &e)
    {
        (void)e;
    }
}

void SettingsManager::setBool(const std::string &key, bool value)
{
    std::unique_lock lock(configMutex);
    try
    {
        auto node = resolveOrCreateKey(config_, key);
        // Written as a YAML bool, not as 0/1: getBool round-trips either,
        // but a config file a person opens should read `true`.
        node = value;
        wasChanged = true;
    }
    catch (const YAML::Exception &e)
    {
        (void)e;
    }
}

} // namespace Settings
// Path: kaiwa_core/include/settings/manager.hpp
