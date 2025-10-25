#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include "nihongo/unicode_convert.hpp"
#include <iostream>
#include <algorithm>
#include <ranges>
#include "dict_search.hpp"
#include <filesystem>
#include <CLI/CLI.hpp>

#if _WIN32
#define YAML_CPP_STATIC_DEFINE
#endif
#include "settings/manager.hpp"

#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
BOOL ctrlCHandler(DWORD ctrlType)
{
  if (ctrlType == CTRL_C_EVENT)
  {
    /*
    LOG_DEBUG("OUCH, did you hit Ctrl-C?\n"
              "Do you really want to quit? [y/n] ");

    auto c = getchar();
    if (c == 'y' || c == 'Y')
    {
      exit(0);
    }
    else
      return FALSE;

    getchar();
    return TRUE;
    */
    LOG_DEBUG("User pressed Ctrl-C.\n");
    exit(0);
  }
  return FALSE;
}
#endif

int main(int argc, char *argv[])
{
  Log::get().configure(TraceType::console);
  Log::get().set_level(TraceSeverity::debug);
#if ((defined(WIN32) || defined(__MINGW32__) || defined(__MINGW64__)))
  if (!SetConsoleCtrlHandler((PHANDLER_ROUTINE)ctrlCHandler, TRUE))
  {
    LOG_DEBUG("Error setting Ctrl-C handler.\n");
  }
#endif

#ifdef KAIWA_DEBUG
  LOG_DEBUG("The tool is running in debug mode.\n");
#endif
  /*
  try
  {

    auto inflector = std::make_unique<Grammar::AnyInflector>("食べる")->createInflector();
    if (!inflector)
    {
      LOG_DEBUG("Failed to create inflector.\n");
      return 1;
    }

    inflector->presentNegative();
    inflector->pastPlain();
    inflector->presentNegative();
    inflector->presentPlain();
    inflector->pastPlain();
    inflector->pastNegative();
    inflector->presentNegativeContinous();
    inflector->presumptiveVolitional();
    inflector->pastPresumptive();
    inflector->passive();
    inflector->potential();
    inflector->causative();
    inflector->causativePassive();
    inflector->imperative();
    inflector->politeForm();
    inflector->desire();
    inflector->easyToDo();
    inflector->difficultyToDo();
    inflector->excessiveness();
    inflector->simultaneous();
    inflector->politeImparative();
    LOG_DEBUG("Result: {}\n", inflector->String());
  }
  catch (std::runtime_error &e)
  {
    LOG_DEBUG("Inflector failed: {}\n", e.what());
  }

  return 0;
  */

  CLI::App app{"Kaiwa_cli - Japanese language tool"};
  std::string luaScript, dictName, userInput, configOverride;
  bool doUpdate = false, force = false;
  bool listDictionaries = false;
  bool toKatakana = false, toHiragana = false, toRomaji = false, toKiriji = false;

  app.add_option("--script", luaScript, "Run a Lua script from a file");
  app.add_option("--string", userInput, "Input string for conversion");
  app.add_flag("--katakana", toKatakana, "Convert input to katakana");
  app.add_flag("--hiragana", toHiragana, "Convert input to hiragana");
  app.add_flag("--romaji", toRomaji, "Convert input to romaji");
  app.add_flag("--kiriji", toKiriji, "Convert input to kiriji");
  app.add_flag("-u,--update", doUpdate, "Update databases");
  app.add_option("--dict", dictName, "Input dictionary name to update");
  app.add_flag("-f,--force", force, "Force update");
  app.add_flag("--list-dicts", listDictionaries, "List available dictionaries and exit");
  app.add_option("--config", configOverride, "Override configuration file path");

  CLI11_PARSE(app, argc, argv);

  if (!configOverride.empty())
  {
    std::filesystem::path overridePath = std::filesystem::u8path(configOverride);
    if (!std::filesystem::exists(overridePath))
    {
      LOG_DEBUG("Configuration override '{}' not found.\n", overridePath.string());
      std::cerr << "Configuration file '" << overridePath.string() << "' not found." << std::endl;
      return 1;
    }

    if (!Settings::SettingsManager::get().reloadFromFile(overridePath.string(), false))
    {
      std::cerr << "Failed to load configuration file '" << overridePath.string() << "'." << std::endl;
      return 1;
    }
  }

  if (listDictionaries)
  {
    auto dictionaries = DictManagement::getAvailableDictionaryNames();
    if (dictionaries.empty())
    {
      std::cout << "No dictionaries are currently configured." << std::endl;
    }
    else
    {
      std::cout << "Available dictionaries:" << std::endl;
      for (const auto &name : dictionaries)
      {
        std::cout << "  - " << name << std::endl;
      }
    }
    return 0;
  }

  if (doUpdate)
  {
    if (dictName.empty())
    {
      LOG_DEBUG("No dictionary name specified, updating all\n");
      DictManagement::updateDatabases();
    }
    else
    {
      LOG_DEBUG("Updating dictionary: {}\n", dictName);
      if (!DictManagement::updateOneDictionary(dictName, force))
      {
        LOG_DEBUG("Failed to update dictionary {}\n", dictName);
        return 1;
      }
    }

    return 0;
  }
  else if (!luaScript.empty())
  {
    LOG_DEBUG("Running script: {}\n", luaScript);
    if (!runScriptFromTextFile(luaScript.c_str()))
    {
      LOG_DEBUG("Error occurred while running script.\n");
      return 1;
    }
  }
  else if (!userInput.empty())
  {
    if ((toKatakana + toHiragana + toRomaji + toKiriji) > 1)
    {
      LOG_DEBUG("Only one conversion type can be specified.\n");
      return 1;
    }
    else if (toKatakana)
    {
      LOG_DEBUG("Converting to katakana.\n");
      LOG_DEBUG("Katakana: {}", KanaProc::fromRomaji(userInput, KanaProc::KanaType::Katakana));
    }
    else if (toHiragana)
    {
      LOG_DEBUG("Converting to hiragana.\n");
      LOG_DEBUG("Hiragana: {}", KanaProc::fromRomaji(userInput, KanaProc::KanaType::Hiragana));
    }
    else if (toRomaji)
    {
      LOG_DEBUG("Converting to romaji.\n");
      LOG_DEBUG("Romaji: {}", KanaProc::toRomaji(userInput, KanaProc::RomanizationType::Hepburn));
    }
    else if (toKiriji)
    {
      LOG_DEBUG("Converting to kiriji.\n");
      LOG_DEBUG("Kiriji: {}", KanaProc::toKiriji(userInput));
    }
    else
    {
      LOG_DEBUG("No conversion type was specified.\n");
      return 1;
    }
  }
  else
  {
    LOG_DEBUG("No command was specified.\n");
  }

  return 0;
}
