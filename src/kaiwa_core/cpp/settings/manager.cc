#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "kaiwa_api.hpp"
#ifdef _WIN32
#include <Windows.h>
#include <Shlobj.h>
#endif

#define INCBIN_PREFIX settings_
#include "incbin.h"

INCTXT(BasicSettings, "basic_settings.yml");

namespace Settings
{
  SettingsManager& SettingsManager::get()
  {
    static SettingsManager instance;
    return instance;
  }

  SettingsManager::SettingsManager()
  {
    const std::string defaultSettingsFileName = "config.yml";
    std::string procDir(getRunningProcessDirectory());
    std::string settingsFile(defaultSettingsFileName);
    auto settingsFullPath = procDir + "/" + settingsFile;
    if (!procDir.empty())
    {
      configPath_ = settingsFullPath;
    }
    else
    {
      configPath_ = defaultSettingsFileName;
    }

    wasChanged = false;
    try
    {
      config_ = YAML::LoadFile(configPath_);
      auto defaultConfig = YAML::Load(settings_BasicSettingsData);

      auto currentVersion = config_["version"].as<int>();
      auto builtinVersion = defaultConfig["version"].as<int>();

      if (builtinVersion > currentVersion)
      {
        LOG_DEBUG("Settings file has to be updated\n");
      }
    }
    catch (const YAML::Exception &e)
    {
      LOG_DEBUG("Error loading config.yml: {}, recreating\n", e.what());
      YAML::Node defaultConfig = YAML::Load(settings_BasicSettingsData);
      config_ = defaultConfig;
      try
      {
        LOG_DEBUG("Saving settings\n");
        std::ofstream fout(configPath_);
        if (!fout.is_open())
        {
          LOG_DEBUG("Failed to open settings file for writing.\n");
          return; // Abort the saving process
        }
        fout << config_ << std::flush;
        fout.close();
      }
      catch (const std::exception &e)
      {
        LOG_DEBUG("An error occurred while saving settings: {}", e.what());
      }
    }
  }

  bool SettingsManager::save()
  {
    if (!wasChanged)
    {
      LOG_DEBUG("Nothing to save\n");
      return true;
    }

    try
    {
      LOG_DEBUG("Saving settings\n");
      std::ofstream fout(configPath_);
      if (!fout.is_open())
      {
        LOG_DEBUG("Failed to open settings file for writing.\n");
        return false;
      }
      fout << config_;
      return true;
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("An error occurred while saving settings: {}", e.what());
    }

    return false;
  }

  DictionaryEntry SettingsManager::getDictionarySettings(const std::string &dictionaryName) const
  {
    DictionaryEntry entry;
    std::shared_lock<std::shared_mutex> lock(configMutex);
    if (!config_["dictionaries"][dictionaryName])
    {
      return entry;
    }

    const YAML::Node &node = config_["dictionaries"][dictionaryName];
    entry.name = dictionaryName;
    entry.enabled = node["enabled"].as<bool>();
    entry.last_update = node["last_update"].as<time_t>();
    for (const auto &it : node["urls"])
    {
      entry.urls.push_back(it.as<std::string>());
    }
    return entry;
  }

  bool SettingsManager::setDictionarySettings(const std::string &dictionaryName, DictionaryEntry &entry)
  {
    std::unique_lock<std::shared_mutex> lock(configMutex);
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
    std::shared_lock<std::shared_mutex> lock(configMutex);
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
    std::shared_lock<std::shared_mutex> lock(configMutex);
    const YAML::Node &node = config_["dictionaries"];
    for (const auto &dictIt : node)
    {
      auto dict = getDictionarySettings(dictIt.first.as<std::string>());
      dictionaries.push_back(dict);
    }
    return dictionaries;
  }

  int SettingsManager::getLoggingLevelSettings() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    const auto &level = config_["log_level"].as<std::string>();
    if (level == "debug")
      return 2;
    else if (level == "warning")
      return 1;
    else if (level == "info")
      return 0;

    LOG_DEBUG("Unknown log level: {}\n", level);
    LOG_DEBUG("Setting log level to info\n");
    return 0;
  }

  int SettingsManager::getLoggingTypeSettings() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    const auto &type = config_["log_type"].as<std::string>();
    if (type == "file")
      return 1;
    else if (type == "console")
      return 0;

    LOG_DEBUG("Unknown log type: {}\n", type);
    LOG_DEBUG("Setting log type to console\n");
    return 0;
  }

  int SettingsManager::getConfigVersion() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    return config_["version"].as<int>();
  }

  std::string SettingsManager::getAppKey() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    return config_["app_key"].as<std::string>();
  }

  std::string SettingsManager::getAppDir() const
  {
#ifdef _WIN32
    auto key = getAppKey();
    if (key.empty())
    {
      return getRunningProcessDirectory();
    }
    return getInstallationPathFromRegistry(key);
#else
    return std::string();
#endif
  }

  std::string SettingsManager::getDictDir() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    return config_["dict_dir"].as<std::string>();
  }

  std::string SettingsManager::getDictFile() const
  {
    std::shared_lock<std::shared_mutex> lock(configMutex);
    return config_["dict_file"].as<std::string>();
  }

  std::string SettingsManager::getInstallationPathFromRegistry(const std::string &appKey) const
  {
    std::string path;
#ifdef _WIN32
    HKEY hKey;
    auto subkey = std::format(R"(SOFTWARE\WOW6432Node\Microsoft\Windows\CurrentVersion\Uninstall\{{{}}}}}_is1)", appKey);
    LOG_DEBUG("Looking for installation path in {}\n", subkey);
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, subkey.c_str(), 0, KEY_READ, &hKey) == ERROR_SUCCESS)
    {
      DWORD dataSize;
      if (RegQueryValueExA(hKey, "InstallLocation", 0, nullptr, nullptr, &dataSize) == ERROR_SUCCESS)
      {
        std::vector<char> data(dataSize);
        if (RegQueryValueExA(hKey, "InstallLocation", 0, nullptr, reinterpret_cast<LPBYTE>(data.data()), &dataSize) == ERROR_SUCCESS)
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
    DWORD length = GetModuleFileNameA(nullptr, &buffer[0], buffer.size());

    if (length == 0 || length == buffer.size())
    {
      // Handle error
      return std::string();
    }

    std::string fullPath(&buffer[0]);
    size_t lastIndex = fullPath.find_last_of("\\");

    if (lastIndex != std::string::npos)
    {
      return fullPath.substr(0, lastIndex);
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

  KAIWA_API bool setDictionaryLastUpdate(const std::string &dictionaryName,
                                        time_t updateTime)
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

  KAIWA_API std::string getMainDatabasePath()
  {
    const std::string MAIN_DATABASE_FILENAME = "corpus.db3";

    std::string appDir(Settings::SettingsManager::get().getAppDir());
    std::string dictDir(Settings::SettingsManager::get().getDictDir());
    std::string dictFileName(Settings::SettingsManager::get().getDictFile());
    std::string defaultDictFileName(MAIN_DATABASE_FILENAME);
    LOG_DEBUG("Dict file: {}\n", dictFileName);

#ifdef _WIN32
    if (!appDir.empty() && !dictDir.empty())
    {
      SHCreateDirectoryExA(nullptr, (appDir + "\\" + dictDir).c_str(), nullptr);
    }
#endif

    std::string fullPath;
    if (!appDir.empty() && !dictDir.empty() && !dictFileName.empty())
    {
#ifdef _WIN32
      fullPath = appDir + "\\" + dictDir + "\\" + dictFileName;
#else
      fullPath = appDir + "/" + dictDir + "/" + dictFileName;
#endif
      LOG_DEBUG("Full path: {}\n", fullPath);
    }

    if (fullPath.empty() && !appDir.empty())
    {
#ifdef _WIN32
      fullPath = appDir + "\\" + defaultDictFileName;
#else
      fullPath = appDir + "/" + defaultDictFileName;
#endif
      LOG_DEBUG("Full path: {}\n", fullPath);
    }

    if (fullPath.empty())
    {
      LOG_DEBUG("Full path is empty, using default\n");
    }

    return fullPath.empty() ? MAIN_DATABASE_FILENAME : fullPath;
  }

  KAIWA_API std::string getUserDatabasePath()
  {
    const std::string USER_DATABASE_FILENAME = "userdict.db3";

    std::string appDir(Settings::SettingsManager::get().getAppDir());
    std::string dictDir(Settings::SettingsManager::get().getDictDir());
    std::string defaultDictFileName(USER_DATABASE_FILENAME);

    std::string fullPath;

    if (!appDir.empty() && !dictDir.empty())
    {
      fullPath = appDir + "/" + dictDir + "/" + USER_DATABASE_FILENAME;
    }

    if (fullPath.empty() && !appDir.empty())
    {
      fullPath = appDir + "/" + defaultDictFileName;
    }

    return fullPath.empty() ? USER_DATABASE_FILENAME : fullPath;
  }

} // namespace Settings
// Path: kaiwa_core/include/settings/manager.hpp
