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

namespace Settings
{
  std::string getMainDatabasePath();
  std::string getUserDatabasePath();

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

  class SettingsManager
  {
  public:
    static SettingsManager &get()
    {
      static SettingsManager instance;
      return instance;
    }

    DictionaryEntry getDictionarySettings(const std::string &dictionaryName);
    bool save();
    bool setDictionarySettings(const std::string &dictionaryName, DictionaryEntry &entry);
    std::vector<DictionaryEntry> getDictionaries();
    RomanizationEntry getRomanizationSettings();
    int getLoggingLevelSettings();
    int getLoggingTypeSettings();
    int getConfigVersion();
    std::string getAppKey();
    std::string getAppDir();
    std::string getDictDir();
    std::string getDictFile();

  private:
    SettingsManager();

    SettingsManager(const SettingsManager &) = delete;
    SettingsManager &operator=(const SettingsManager &) = delete;
    SettingsManager(SettingsManager &&) = delete;
    SettingsManager &operator=(SettingsManager &&) = delete;

    std::string getInstallationPathFromRegistry(const std::string &appKey);
    std::string getRunningProcessDirectory();

    YAML::Node config_;
    std::string configPath_;
    std::shared_mutex configMutex;
    bool wasChanged;
  };
}