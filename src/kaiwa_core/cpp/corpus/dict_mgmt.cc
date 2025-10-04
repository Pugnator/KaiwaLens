#include <filesystem>

#include "xmlhelper.hpp"
#include "dict_mgmt.hpp"
#include "nihongo/nihongo.hpp"
#include "settings/manager.hpp"

#include "tatoeba_dict_compiler.hpp"
#include "tatoeba_audio_compiler.hpp"
#include "wordnet_syn_dict_compiler.hpp"
#include "jm_dict_compiler.hpp"
#include "kanji_dict_compiler.hpp"
#include "jlpt_dict_compiler.hpp"
#include "kanji_vg_dict_compiler.hpp"
#include "uni_dict_compiler.hpp"

#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "../sqlite3/sqlite3.h"

#include "libxml/xmlmemory.h"
#include <SQLiteCpp/SQLiteCpp.h>
#include "utils.hpp"
#include <atomic>

namespace DictManagement
{
  namespace
  {
    std::atomic<bool> g_cancelRequested{false};
    std::atomic<bool> g_cancelledLastRun{false};

    bool shouldCancel(ProgressCallback progressCallback, int progressValue = 100, const char *message = "Update cancelled.")
    {
      if (!g_cancelRequested.load(std::memory_order_relaxed))
      {
        return false;
      }

      g_cancelledLastRun.store(true, std::memory_order_relaxed);
      if (progressCallback != nullptr)
      {
        progressCallback(progressValue, message);
      }
      g_cancelRequested.store(false, std::memory_order_relaxed);
      return true;
    }
  }

  bool updateOneDictionary (const std::string &dictName, bool force)
  {
    RECORD_CALL();
    std::unique_ptr<BaseDictCompiler> compiler;
    if (dictName == "JMdict")
    {
      compiler = JmdictCompiler::JmdictCompilerPtr();
    }
    else if (dictName == "KanjiVG")
    {
      compiler = KanjiVgDictCompilerDom::KanjiVgDictCompilerPtr();
    }
    else if (dictName == "Tatoeba")
    {
      compiler = TatoebaDictCompiler::TatoebaCompilerPtr();
    }
    else if (dictName == "TatoebaAudio")
    {
      compiler = TatoebaAudioCompiler::TatoebaAudioCompilerPtr();
    }
    else if (dictName == "WordNetSynonyms")
    {
      compiler = WordNetSynonymsCompiler::WordNetSynonymsCompilerPtr();
    }
    else if (dictName == "JLPT")
    {
      compiler = JlptDictCompiler::JlptCompilerPtr();
    }
    else if (dictName == "UniDic")
    {
      compiler = UniDictCompiler::UniDictCompilerPtr();
    }
    else
    {
      LOG_DEBUG("Unknown dictionary name: {}\n", dictName);
      return false;
    }
    updateDictionary(compiler.get(), force);
    return true;
  }
  struct DictUpdateResult
  {
    bool success;
    std::string dictionaryName;
  };

  bool backupDatabase()
  {
    RECORD_CALL();
    if (!std::filesystem::exists(Settings::getMainDatabasePath()))
    {
      return true;
    }
    auto source = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    auto backup = std::make_unique<SQLite::Database>(DictManagement::MAIN_DATABASE_BACKUP_FILENAME, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);

    auto backupHandle = sqlite3_backup_init(backup->getHandle(), "main", source->getHandle(), "main");
    if (backupHandle == nullptr)
    {
      return false;
    }

    // copy all data at once
    int err = sqlite3_backup_step(backupHandle, -1);
    if (err != SQLITE_DONE)
    {
      sqlite3_backup_finish(backupHandle);
      return false;
    }

    // clean up and return
    err = sqlite3_backup_finish(backupHandle);
    return err == SQLITE_DONE ? true : false;
  }

  bool recoverDatabase()
  {
    RECORD_CALL();
    auto source = std::make_unique<SQLite::Database>(DictManagement::MAIN_DATABASE_BACKUP_FILENAME, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    auto destination = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
    destination->exec(Nihongo::SQL_DROP_ALL);

    auto backupHandle = sqlite3_backup_init(destination->getHandle(), "main", source->getHandle(), "main");
    if (backupHandle == nullptr)
    {
      return false;
    }

    // copy all data at once
    int err = sqlite3_backup_step(backupHandle, -1);
    if (err != SQLITE_DONE)
    {
      sqlite3_backup_finish(backupHandle);

      return false;
    }

    // clean up and return
    err = sqlite3_backup_finish(backupHandle);
    return err == SQLITE_DONE ? true : false;
  }

  bool updateDictionary(BaseDictCompiler *compiler, bool forceUpdate)
  {
    RECORD_CALL();
    
    auto result = compiler->compile(forceUpdate);
    if (result == UpdateResult::NoUpdateRequired)
    {
      LOG_DEBUG("Dictionary {} is up to date, skipped\n", compiler->getSelfName());
      return true;
    }

    if (result == UpdateResult::Disabled)
    {
      LOG_DEBUG("Dictionary {} is disabled, skipped\n", compiler->getSelfName());
      return true;
    }

    if (result == UpdateResult::Success)
    {
      LOG_DEBUG("Dictionary compiled successfully\n");
      auto corpus = Nihongo::CorpusBaseFactory::create();
      LOG_DEBUG("Merging to the main database\n");
      bool updateResult = corpus->mergeDatabase(compiler->getSelfFileNameRef());
      if (updateResult)
      {
        LOG_DEBUG("Dictionary {} updated successfully\n", compiler->getSelfName());
        auto dict = Settings::SettingsManager::get().getDictionarySettings(compiler->getSelfName());
        dict.last_update = time(nullptr);
        Settings::SettingsManager::get().setDictionarySettings(compiler->getSelfName(), dict);
      }
      return updateResult;
    }

    return false;
  }

  bool updateKanji(bool force)
  {
    RECORD_CALL();
    auto compiler = KanjiDictCompiler::KanjiDictCompilerPtr();
    auto result = updateDictionary(compiler.get(), force);
    return result;
  }

  bool updateKanjiVG(bool force)
  {
    RECORD_CALL();
    auto compiler = KanjiVgDictCompilerDom::KanjiVgDictCompilerPtr();
    auto result = updateDictionary(compiler.get(), force);
    return result;
  }

  bool updateJmDict(bool force)
  {
    RECORD_CALL();
    auto compiler = JmdictCompiler::JmdictCompilerPtr();
    return updateDictionary(compiler.get(), force);
  }

  bool updateTatoebaDict(bool force)
  {
    RECORD_CALL();
    auto compiler = TatoebaDictCompiler::TatoebaCompilerPtr();
    return updateDictionary(compiler.get(), force);
  }

  bool updateTatoebaAudio(bool force)
  {
    RECORD_CALL();
    auto compiler = TatoebaAudioCompiler::TatoebaAudioCompilerPtr();
    return updateDictionary(compiler.get(), force);
  }

  bool updateWordNetSynonyms(bool force)
  {
    RECORD_CALL();
    auto compiler = WordNetSynonymsCompiler::WordNetSynonymsCompilerPtr();
    return updateDictionary(compiler.get(), force);
  }

  bool updateJLPTdict()
  {
    RECORD_CALL();
    auto compiler = JlptDictCompiler::JlptCompilerPtr();
    auto result = updateDictionary(compiler.get());
    return result;
  }

  bool updateUniDic(bool force)
  {
    RECORD_CALL();
    auto compiler = UniDictCompiler::UniDictCompilerPtr();
    auto result = updateDictionary(compiler.get(), force);
    return result;
  }

  bool removeDictionaries()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto base = Nihongo::CorpusBaseFactory::create();
      base->dropAll();
      base->vacuum();
    }
    catch (const std::exception &e)
    {
      LOG_DEBUG("Failed to drop all tables with {0}\n", e.what());
      result = false;
    }
    return result;
  }

  bool isKanjiEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db,
                              "SELECT"
                              "(SELECT COUNT(*) FROM KanjiDict) + "
                              "(SELECT COUNT(*) FROM KanjiDictMeaning) +"
                              "(SELECT COUNT(*) FROM KanjiDictNanori) +"
                              "(SELECT COUNT(*) FROM KanjiDictOn) +"
                              "(SELECT COUNT(*) FROM KanjiDictKun)");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if KanjiDict is empty with {}\n", e.what());
    }
    return result;
  }

  bool isKanjiVGEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db,
                              "SELECT"
                              "(SELECT COUNT(*) FROM KanjiVG) +"
                              "(SELECT COUNT(*) FROM KanjiVG_group) +"
                              "(SELECT COUNT(*) FROM KanjiVG_stroke)");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if KanjiVG is empty with {0}\n", e.what());
    }
    return result;
  }

  bool isJmDictEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db,
                              "SELECT"
                              "(SELECT COUNT(*) FROM KanjiElement) + "
                              "(SELECT COUNT(*) FROM ReadElement) +"
                              "(SELECT COUNT(*) FROM SenseElement) +"
                              "(SELECT COUNT(*) FROM POS) +"
                              "(SELECT COUNT(*) FROM GLOSS) +"
                              "(SELECT COUNT(*) FROM MISC)");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if JM dict is empty with {0}\n", e.what());
    }
    return result;
  }

  bool isTatoebaDictEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db,
                              "SELECT"
                              "(SELECT COUNT(*) FROM TatoebaJPNExamples) + "
                              "(SELECT COUNT(*) FROM TatoebaIndices)");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if Tatoeba dict is empty with {0}\n", e.what());
    }
    return result;
  }

  bool isTatoebaAudioEmpty()
  {
    RECORD_CALL();
    bool result = true;
    LOG_DEBUG("Checking if Tatoeba audio is empty\n");
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db, "SELECT COUNT(*) FROM TatoebaAudio");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
      LOG_DEBUG("TatoebaAudio count: {}\n", query.getColumn(0).getInt());
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if Tatoeba audio is empty with {0}\n", e.what());
    }
    return result;
  }

  bool isJLPTdictEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db, "SELECT COUNT(*) FROM JLPT");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if JLPT dict is empty with {0}\n", e.what());
    }
    return result;
  }

  bool isUniDicEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db, "SELECT COUNT(*) FROM UniDic");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if UniDic is empty with {}\n", e.what());
    }
    return result;
  }

  bool isWordNetSynonymsEmpty()
  {
    RECORD_CALL();
    bool result = true;
    try
    {
      auto db = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
      SQLite::Statement query(*db, "SELECT COUNT(*) FROM WordNetSynonyms");
      query.executeStep();
      result = query.getColumn(0).getInt() == 0;
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Failed to check if WordNet synonyms is empty with {}\n", e.what());
    }
    return result;
  }

  bool reindexDatabases()
  {
    RECORD_CALL();
    LOG_DEBUG("Starting dictionary reindex\n");
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    // custom memory allocation functions. For better error handling.
    try
    {
      auto base_ = Nihongo::CorpusBaseFactory::create();
      base_->dropIndex();
      SQLite::Statement queryList(*base_->getDatabase(), "SELECT name FROM sqlite_master WHERE type='table'");

      while (queryList.executeStep())
      {
        std::string tableName = queryList.getColumn(0).getText();
        if (tableName == "sqlite_sequence")
        {
          continue;
        }
        std::string indexQuery;
        switch (SQLBuilder::StringToTableName(tableName))
        {
        case TableName::GLOSS:
          indexQuery = "CREATE INDEX idx_gloss_entry_lang ON GLOSS(entry_id, g_lang, gloss);";
          break;
        case TableName::ReadElement:
          indexQuery = "CREATE INDEX idx_readelement_entryid ON ReadElement(entry_id);";
          break;
        case TableName::KanjiDict:
          indexQuery = "CREATE INDEX idx_kanjidict_id ON KanjiDict(ID);";
          break;

        default:
          continue;
        }
        SQLite::Statement indexSt(*base_->getDatabase(), indexQuery);
        indexSt.exec();
        indexSt.reset();
      }
      base_->getDatabase()->exec(Nihongo::SQL_VACUUM);
      base_->getDatabase()->exec(Nihongo::SQL_CHECKPOINT);
    }
    catch (const SQLite::Exception &e)
    {
      LOG_DEBUG("Database reindex failed with: {} {}:{}\n", e.what(), __FUNCTION__, __LINE__);
      return false;
    }
    std::chrono::steady_clock::time_point end = std::chrono::steady_clock::now();
    LOG_DEBUG("In total the reindex took {0}s\n", std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);
    return true;
  }

  bool updateDatabases(ProgressCallback progressCallback)
  {
    RECORD_CALL();
    LOG_DEBUG("Starting dictionary update\n");
  g_cancelledLastRun.store(false, std::memory_order_relaxed);
    std::chrono::steady_clock::time_point begin = std::chrono::steady_clock::now();
    // custom memory allocation functions. For better error handling.
    if (xmlMemSetup(&xmlFreeFuncEx, &xmlMallocFuncEx, &xmlReallocFuncEx, &xmlStrdupFuncEx))
    {
      LOG_DEBUG("Failed to reallocate memory functions\n");
      return false;
    }

    auto checkCancel = [&](int progressValue) {
      return shouldCancel(progressCallback, progressValue, "Cancelling update...");
    };

    if (progressCallback != nullptr)
      progressCallback(10, "Updating the JLPT dictionary");

    if (checkCancel(10))
      return false;

    // Create a vector to store the results
    if (updateJLPTdict())
    {
      LOG_DEBUG("JLPT dictionary updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update JLPT dictionary\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(20, "Updating the JM dict");

    if (checkCancel(20))
      return false;

    if (updateJmDict())
    {
      LOG_DEBUG("JM dictionary updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update JM dictionary\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(30, "Updating the Tatoeba dict");

    if (checkCancel(30))
      return false;

    if (updateTatoebaDict())
    {
      LOG_DEBUG("Tatoeba dictionary updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update Tatoeba dictionary\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(40, "Updating the Tatoeba audio");

    if (checkCancel(40))
      return false;

    if (updateTatoebaAudio())
    {
      LOG_DEBUG("Tatoeba audio updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update Tatoeba audio\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(50, "Updating the Kanji dict");

    if (checkCancel(50))
      return false;

    if (updateKanji())
    {
      LOG_DEBUG("Kanji dictionary updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update Kanji dictionary\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(60, "Updating the KanjiVG dict");

    if (checkCancel(60))
      return false;

    if (updateKanjiVG())
    {
      LOG_DEBUG("KanjiVG dictionary updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update KanjiVG dictionary\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(70, "Updating the WordNet synonyms");

    if (checkCancel(70))
      return false;

    if (updateWordNetSynonyms())
    {
      LOG_DEBUG("WordNet synonyms updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update WordNet synonyms\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(80, "Updating the UniDic");

    if (checkCancel(80))
      return false;

    if (updateUniDic())
    {
      LOG_DEBUG("UniDic updated successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to update UniDic\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(90, "Updating the settings");

    if (checkCancel(90))
      return false;

    if (reindexDatabases())
    {
      LOG_DEBUG("Databases reindexed successfully\n");
    }
    else
    {
      LOG_DEBUG("Failed to reindex databases\n");
      return false;
    }

    if (progressCallback != nullptr)
      progressCallback(95, "Updating the settings");

    if (checkCancel(95))
      return false;

    // Update the settings
    auto end = std::chrono::steady_clock::now();
    LOG_DEBUG("In total the update took {0}s\n", std::chrono::duration_cast<std::chrono::microseconds>(end - begin).count() / 1000000);

    if (progressCallback != nullptr)
      progressCallback(100, "Update completed");

    return true;
  }

  void cancelUpdate()
  {
    g_cancelRequested.store(true, std::memory_order_relaxed);
  }

  bool isUpdateCancelled()
  {
    return g_cancelledLastRun.load(std::memory_order_relaxed);
  }
}