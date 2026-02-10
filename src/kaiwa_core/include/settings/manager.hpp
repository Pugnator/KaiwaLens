#pragma once
#include <string>
#include <vector>
#include <shared_mutex>
#if WIN32
#ifndef YAML_CPP_STATIC_DEFINE
#define YAML_CPP_STATIC_DEFINE
#endif
#endif
#include "yaml-cpp/yaml.h"
#include "kaiwa_api.hpp"

namespace Settings
{
  std::string KAIWA_API getMainDatabasePath();
  std::string KAIWA_API getUserDatabasePath();

  struct DictionaryEntry
  {
    std::string name;
    std::vector<std::string> urls;
    bool enabled;
    time_t last_update;
  };

  struct RomanizationEntry
  {
    std::string mode;
  };

  class KAIWA_API SettingsManager
  {
  public:
    static SettingsManager &get();

    DictionaryEntry getDictionarySettings(const std::string &dictionaryName) const;
    bool save();
    bool setDictionarySettings(const std::string &dictionaryName, DictionaryEntry &entry);
    std::vector<DictionaryEntry> getDictionaries() const;
    RomanizationEntry getRomanizationSettings() const;
    int getLoggingLevelSettings() const;
    int getLoggingTypeSettings() const;
    int getConfigVersion() const;
    std::string getAppKey() const;
    std::string getAppDir() const;
    std::string getDictDir() const;
    std::string getDictFile() const;
    bool reloadFromFile(const std::string &path, bool createIfMissing = true);
    std::string getConfigPath() const;

  private:
    SettingsManager();

    SettingsManager(const SettingsManager &) = delete;
    SettingsManager &operator=(const SettingsManager &) = delete;
    SettingsManager(SettingsManager &&) = delete;
    SettingsManager &operator=(SettingsManager &&) = delete;

  std::string getInstallationPathFromRegistry(const std::string &appKey) const;
  std::string getRunningProcessDirectory() const;
  bool loadConfigFromPath(const std::string &path, bool createIfMissing);

    YAML::Node config_;
    std::string configPath_;
    mutable std::shared_mutex configMutex;
    bool wasChanged;
  };
}