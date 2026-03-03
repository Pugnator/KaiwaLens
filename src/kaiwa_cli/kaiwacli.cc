#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include "nihongo/unicode_convert.hpp"
#include <iostream>
#include <algorithm>
#include <ranges>
#include "dict_search.hpp"
#include <filesystem>
#include <thread>
#include <chrono>
#include <CLI/CLI.hpp>
#include <nihongo/anki/ankiconnect_api.h>

using enum AcErrorCode;
using enum AcStatus;
using enum AcLogLevel;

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

  // ──────── Anki subcommand ────────
  auto *ankiCmd = app.add_subcommand("anki", "AnkiConnect integration commands");
  ankiCmd->require_subcommand(1);

  std::string ankiDbPath = (std::filesystem::path(Settings::getMainDatabasePath())
                                .parent_path() /
                            "ankiconnect.db3")
                               .string();
  ankiCmd->add_option("--db", ankiDbPath, "AnkiConnect database path");

  // anki check
  auto *ankiCheck = ankiCmd->add_subcommand("check", "Check AnkiConnect connection");

  // anki decks
  auto *ankiDecks = ankiCmd->add_subcommand("decks", "List available Anki decks");

  // anki models
  auto *ankiModels = ankiCmd->add_subcommand("models", "List available note types");

  // anki fields <model>
  std::string ankiModelName;
  auto *ankiFields = ankiCmd->add_subcommand("fields", "List fields for a note type");
  ankiFields->add_option("model", ankiModelName, "Note type name")->required();

  // anki import [--query Q] [--limit N]
  std::string ankiImportQuery;
  int ankiImportLimit = 0;
  auto *ankiImport = ankiCmd->add_subcommand("import", "Import due items from Anki");
  ankiImport->add_option("--query,-q", ankiImportQuery, "Anki search query (default: is:due)");
  ankiImport->add_option("--limit,-n", ankiImportLimit, "Max items to import (0 = all)");

  // anki add <surface> [--reading R] [--meaning M] [--deck D] [--model M]
  std::string ankiAddSurface, ankiAddReading, ankiAddMeaning, ankiAddDeck, ankiAddModel, ankiAddTags;
  auto *ankiAdd = ankiCmd->add_subcommand("add", "Add a note to Anki");
  ankiAdd->add_option("surface", ankiAddSurface, "Expression to add")->required();
  ankiAdd->add_option("--reading,-r", ankiAddReading, "Reading");
  ankiAdd->add_option("--meaning,-m", ankiAddMeaning, "Meaning");
  ankiAdd->add_option("--deck,-d", ankiAddDeck, "Target deck");
  ankiAdd->add_option("--model", ankiAddModel, "Note type");
  ankiAdd->add_option("--tags,-t", ankiAddTags, "Space-separated tags");

  // anki status
  auto *ankiStatus = ankiCmd->add_subcommand("status", "Show local DB stats");

  // anki card <id>
  int64_t ankiCardId = 0;
  auto *ankiCard = ankiCmd->add_subcommand("card", "Get a study item by local DB ID");
  ankiCard->add_option("id", ankiCardId, "Local DB row ID")->required();

  // anki create-deck <name>
  std::string ankiNewDeckName;
  auto *ankiCreateDeck = ankiCmd->add_subcommand("create-deck", "Create a new deck in Anki");
  ankiCreateDeck->add_option("name", ankiNewDeckName, "Deck name (use :: for nesting)")->required();

  CLI11_PARSE(app, argc, argv);

  if (!configOverride.empty())
  {
    std::filesystem::path overridePath(reinterpret_cast<const char8_t *>(configOverride.c_str()));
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

  // ──────── Anki subcommand handlers ────────
  if (ankiCmd->parsed())
  {
    AcHandle anki = ac_create(ankiDbPath.c_str());
    if (!anki)
    {
      std::cerr << "Error: Failed to create AnkiConnect context (db: " << ankiDbPath << ")" << std::endl;
      return 1;
    }

    // Wire a simple log callback so operations print diagnostics
    ac_set_log_callback(anki, [](int level, const char *msg, void *)
                        {
      const char *tag = "???";
      switch (static_cast<AcLogLevel>(level)) {
        case AC_LOG_ERROR: tag = "ERR"; break;
        case AC_LOG_WARN:  tag = "WRN"; break;
        case AC_LOG_INFO:  tag = "INF"; break;
        case AC_LOG_DEBUG: tag = "DBG"; break;
      }
      std::cerr << "[anki:" << tag << "] " << msg << std::endl; }, nullptr);

    int exitCode = 0;

    if (ankiCheck->parsed())
    {
      std::cout << "Checking AnkiConnect connection..." << std::endl;
      AcStatus status = ac_check_connection(anki);
      int ver = ac_get_version(anki);

      switch (status)
      {
      case AC_STATUS_CONNECTED:
        std::cout << "Connected (AnkiConnect v" << ver << ")" << std::endl;
        break;
      case AC_STATUS_DISCONNECTED:
        std::cout << "Disconnected — is Anki running with AnkiConnect installed?" << std::endl;
        exitCode = 1;
        break;
      case AC_STATUS_VERSION_MISMATCH:
        std::cout << "Version mismatch (v" << ver << "). Need AnkiConnect v6+." << std::endl;
        exitCode = 1;
        break;
      default:
        std::cout << "Unknown status." << std::endl;
        exitCode = 1;
        break;
      }
    }
    else if (ankiDecks->parsed())
    {
      char **names = nullptr;
      int count = ac_get_deck_names(anki, &names);
      if (count < 0)
      {
        std::cerr << "Error: Could not fetch deck names. Is Anki running?" << std::endl;
        exitCode = 1;
      }
      else if (count == 0)
      {
        std::cout << "No decks found." << std::endl;
      }
      else
      {
        std::cout << "Decks (" << count << "):" << std::endl;
        for (int i = 0; i < count; ++i)
          std::cout << "  " << (i + 1) << ". " << names[i] << std::endl;
        ac_free_strings(names, count);
      }
    }
    else if (ankiModels->parsed())
    {
      char **names = nullptr;
      int count = ac_get_model_names(anki, &names);
      if (count < 0)
      {
        std::cerr << "Error: Could not fetch model names. Is Anki running?" << std::endl;
        exitCode = 1;
      }
      else if (count == 0)
      {
        std::cout << "No models found." << std::endl;
      }
      else
      {
        std::cout << "Models (" << count << "):" << std::endl;
        for (int i = 0; i < count; ++i)
          std::cout << "  " << (i + 1) << ". " << names[i] << std::endl;
        ac_free_strings(names, count);
      }
    }
    else if (ankiFields->parsed())
    {
      char **fields = nullptr;
      int count = ac_get_model_fields(anki, ankiModelName.c_str(), &fields);
      if (count < 0)
      {
        std::cerr << "Error: Could not fetch fields for \"" << ankiModelName << "\". Is Anki running?" << std::endl;
        exitCode = 1;
      }
      else if (count == 0)
      {
        std::cout << "No fields found for \"" << ankiModelName << "\"." << std::endl;
      }
      else
      {
        std::cout << "Fields for \"" << ankiModelName << "\" (" << count << "):" << std::endl;
        for (int i = 0; i < count; ++i)
          std::cout << "  " << (i + 1) << ". " << fields[i] << std::endl;
        ac_free_strings(fields, count);
      }
    }
    else if (ankiImport->parsed())
    {
      // Wire progress callback for import
      ac_set_progress_callback(anki, [](int pct, const char *stage, const char *msg, void *)
                               { std::cout << "\r[" << pct << "%] " << msg << std::flush; }, nullptr);

      const char *q = ankiImportQuery.empty() ? nullptr : ankiImportQuery.c_str();
      AcErrorCode err = ac_import_due(anki, q, ankiImportLimit);
      if (err == AC_ERR_BUSY)
      {
        std::cerr << "Error: Another operation is already in progress." << std::endl;
        exitCode = 1;
      }
      else if (err != AC_OK)
      {
        std::cerr << "Error: Failed to start import (code " << static_cast<int>(err) << ")." << std::endl;
        exitCode = 1;
      }
      else
      {
        // Wait for async completion
        while (ac_is_busy(anki))
          std::this_thread::sleep_for(std::chrono::milliseconds(100));

        std::cout << std::endl;
        AcResult result = ac_get_last_result(anki);
        if (result.error_code == AC_OK)
          std::cout << "Imported " << result.count << " items." << std::endl;
        else
        {
          std::cerr << "Import failed (code " << static_cast<int>(result.error_code) << "): "
                    << ac_get_last_error(anki) << std::endl;
          exitCode = 1;
        }
      }
    }
    else if (ankiAdd->parsed())
    {
      ac_set_progress_callback(anki, [](int, const char *, const char *msg, void *)
                               { std::cout << msg << std::endl; }, nullptr);

      AcNoteFields note{};
      note.surface = ankiAddSurface.c_str();
      note.reading = ankiAddReading.empty() ? nullptr : ankiAddReading.c_str();
      note.meaning = ankiAddMeaning.empty() ? nullptr : ankiAddMeaning.c_str();
      note.deck = ankiAddDeck.empty() ? nullptr : ankiAddDeck.c_str();
      note.model = ankiAddModel.empty() ? nullptr : ankiAddModel.c_str();
      note.tags = ankiAddTags.empty() ? nullptr : ankiAddTags.c_str();
      note.example_ja = nullptr;
      note.example_en = nullptr;

      AcErrorCode err = ac_add_note(anki, &note);
      if (err == AC_ERR_BUSY)
      {
        std::cerr << "Error: Another operation is already in progress." << std::endl;
        exitCode = 1;
      }
      else if (err != AC_OK)
      {
        std::cerr << "Error: Failed to enqueue add-note (code " << static_cast<int>(err) << ")." << std::endl;
        exitCode = 1;
      }
      else
      {
        while (ac_is_busy(anki))
          std::this_thread::sleep_for(std::chrono::milliseconds(100));

        AcResult result = ac_get_last_result(anki);
        if (result.error_code == AC_OK)
          std::cout << "Added note (ID: " << result.note_id << ")." << std::endl;
        else if (result.error_code == AC_ERR_DUPLICATE)
          std::cout << "Already in Anki (duplicate)." << std::endl;
        else
        {
          std::cerr << "Add failed (code " << static_cast<int>(result.error_code) << "): "
                    << ac_get_last_error(anki) << std::endl;
          exitCode = 1;
        }
      }
    }
    else if (ankiStatus->parsed())
    {
      int total = ac_get_item_count(anki, nullptr);
      std::cout << "Local DB: " << ankiDbPath << std::endl;
      std::cout << "Total study items: " << total << std::endl;

      // Try to check connection too
      AcStatus status = ac_check_connection(anki);
      int ver = ac_get_version(anki);
      std::cout << "Connection: ";
      if (status == AC_STATUS_CONNECTED)
        std::cout << "Connected (v" << ver << ")" << std::endl;
      else if (status == AC_STATUS_DISCONNECTED)
        std::cout << "Disconnected" << std::endl;
      else if (status == AC_STATUS_VERSION_MISMATCH)
        std::cout << "Version mismatch (v" << ver << ")" << std::endl;
      else
        std::cout << "Unknown" << std::endl;
    }
    else if (ankiCard->parsed())
    {
      AcStudyItem *item = ac_get_item(anki, ankiCardId);
      if (!item)
      {
        std::cerr << "No item found with ID " << ankiCardId << std::endl;
        exitCode = 1;
      }
      else
      {
        std::cout << "ID:       " << item->local_id << std::endl;
        std::cout << "Surface:  " << (item->surface ? item->surface : "") << std::endl;
        std::cout << "Reading:  " << (item->reading ? item->reading : "") << std::endl;
        std::cout << "Meaning:  " << (item->meaning ? item->meaning : "") << std::endl;
        if (item->example_ja)
          std::cout << "例文(JP): " << item->example_ja << std::endl;
        if (item->example_en)
          std::cout << "例文(EN): " << item->example_en << std::endl;
        if (item->tags)
          std::cout << "Tags:     " << item->tags << std::endl;
        if (item->deck)
          std::cout << "Deck:     " << item->deck << std::endl;
        if (item->model)
          std::cout << "Model:    " << item->model << std::endl;
        if (item->jlpt_level)
          std::cout << "JLPT:     " << item->jlpt_level << std::endl;
        if (item->anki_note_id)
          std::cout << "Anki ID:  " << item->anki_note_id << std::endl;
        ac_free_item(item);
      }
    }
    else if (ankiCreateDeck->parsed())
    {
      int ok = ac_create_deck(anki, ankiNewDeckName.c_str());
      if (ok)
        std::cout << "Deck \"" << ankiNewDeckName << "\" created (or already exists)." << std::endl;
      else
      {
        std::cerr << "Failed to create deck \"" << ankiNewDeckName << "\". Is Anki running?" << std::endl;
        exitCode = 1;
      }
    }

    ac_destroy(anki);
    return exitCode;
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
