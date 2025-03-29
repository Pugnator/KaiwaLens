#pragma once

#include <string>

#define USEKAIWALIBRARY
#include "kaiwa_api.hpp"

#include <functional>
using ProgressCallback = std::function<void(int, const char*)>;

class BaseDictCompiler;

namespace DictManagement
{  
  const std::string MAIN_DATABASE_BACKUP_FILENAME = "corpus.db3.bak"; 

  std::string getFilePath(const std::string &url);

  bool backupDatabase();
  bool recoverDatabase();
  KAIWA_API bool updateDatabases(ProgressCallback progressCallback = nullptr);
  KAIWA_API bool reindexDatabases();
  bool updateDictionary(BaseDictCompiler *compiler, bool forceUpdate = false);
  KAIWA_API bool updateKanji(bool force = false);
  KAIWA_API bool updateKanjiVG(bool force = false);
  KAIWA_API bool updateJmDict(bool force = false);
  KAIWA_API bool updateTatoebaDict(bool force = false);
  KAIWA_API bool updateTatoebaAudio(bool force = false);
  KAIWA_API bool updateJLPTdict();
  KAIWA_API bool updateUniDic(bool force = false);
  KAIWA_API bool updateWordNetSynonyms(bool force = false);
  
  KAIWA_API bool removeDictionaries();

  KAIWA_API bool isKanjiVGEmpty();
  KAIWA_API bool isKanjiEmpty();
  KAIWA_API bool isJmDictEmpty();
  KAIWA_API bool isTatoebaDictEmpty();
  KAIWA_API bool isJLPTdictEmpty();
}