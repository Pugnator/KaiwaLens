#pragma once
#include <memory>
#include <cstdint>
#include <ctime>
#include <functional>
#include <string>
#include <vector>

#include "dict_search.hpp"
#include "search_request.hpp"
#include "kana_proc.hpp"
#include "nihongo/grammar/stemmer.hpp"

using ProgressCallback = std::function<void(int, const char *)>;

enum class SearchErrorCode
{
  KanjiNotFound = 99000
};

enum class WordOrder
{
  Tategaki,
  Yokogaki
};

enum class Mode
{
  ReadingOnly,
  JapaneseOnly,
  CyrOnly,
  LatOnly,
  Any
};

namespace DictManagement
{
  bool updateDatabases(const ProgressCallback &progressCallback = nullptr);
  void cancelUpdate();
  bool isUpdateCancelled();
  bool reindexDatabases();
  bool removeDictionaries();
  bool updateKanji(bool force = false);
  bool updateKanjiVG(bool force = false);
  bool updateJmDict(bool force = false);
  bool updateTatoebaDict(bool force = false);
  bool updateTatoebaAudio(bool force = false);
  bool updateJLPTdict();
  bool updateUniDic(bool force = false);
  bool updateWordNetSynonyms(bool force = false);
  bool updateOneDictionary(const std::string &dictName, bool force = false);
  std::vector<std::string> getAvailableDictionaryNames();
  bool isKanjiVGEmpty();
  bool isKanjiEmpty();
  bool isJmDictEmpty();
  bool isTatoebaDictEmpty();
  bool isTatoebaAudioEmpty();
  bool isJLPTdictEmpty();
  bool isUniDicEmpty();
  bool isWordNetSynonymsEmpty();
}

namespace Notes
{
  bool notesAddWord(const uint32_t jmid, int64_t userId);
  bool notesRmWord(const uint32_t jmid, int64_t userId);
  bool notesAddKanji(const uint32_t kanjiId, int64_t userId);
  bool notesRmKanji(const uint32_t kanjiId, int64_t userId);
  bool notesAddSentence(const uint32_t tatoebaId, int64_t userId);
  bool notesRmSentence(const uint32_t tatoebaId, int64_t userId);
  bool notesIsWordAdded(const uint32_t jmid, int64_t userId);
  bool notesIsKanjiAdded(const uint32_t kanjiId, int64_t userId);
  bool notesIsSentenceAdded(const uint32_t tatoebaId, int64_t userId);

  void notesWordNotesListClear(int64_t userId);
  void notesKanjiNotesListClear(int64_t userId);
  void notesSentenceNotesListClear(int64_t userId);

  bool notesExportWordList(int64_t userId, const std::string &filename);
  bool notesExportKanjiList(int64_t userId, const std::string &filename);
  bool notesExportSentenceList(int64_t userId, const std::string &filename);
  bool notesImportWordList(int64_t userId, const std::string &filename);
  bool notesImportKanjiList(int64_t userId, const std::string &filename);
  bool notesImportSentenceList(int64_t userId, const std::string &filename);
  std::vector<uint32_t> notesGetUserWordNotesList(int64_t userId);
  std::vector<uint32_t> notesGetUserKanjiNotesList(int64_t userId);
  std::vector<uint32_t> notesGetUserSentenceNotesList(int64_t userId);
}

bool runScriptFromTextFile(const char *fileName);
namespace Settings
{
  std::vector<std::string> getDictionaryNames();
  std::vector<std::string> getDictionaryUrls(const std::string &dictionaryName);
  bool isDictionaryEnabled(const std::string &dictionaryName);
  void setDictionaryEnabled(const std::string &dictionaryName, bool enabled);
  time_t getDictionaryLastUpdate(const std::string &dictionaryName);
  bool setDictionaryLastUpdate(const std::string &dictionaryName, time_t updateTime);
  std::string getRomanizationMode();
  std::string getMainDatabasePath();
}

namespace UnicodeConvert
{
  std::u32string toUTF32(const std::string &source);
  std::u32string toUTF32(const std::wstring &source);
  std::string fromUTF32(const std::u32string &source);
}

namespace Training
{
  class JlptTraining
  {
  public:
    using Ptr = std::unique_ptr<JlptTraining>;

    explicit JlptTraining(uint32_t level = 0);
    JlptTraining(const JlptTraining &) = delete;
    JlptTraining &operator=(const JlptTraining &) = delete;

    std::string getRandomWord() const;
    std::string getRandomKanaWord(uint32_t len, float hiraganaPercentage = 0.5f) const;
    std::string getRandomRomajiWord(uint32_t len) const;
    std::string getRandomKirijiWord(uint32_t len) const;
    std::string getRandomExampleForWord(const std::string &word) const;
    uint32_t getRandomExampleIDForLevel() const;
    uint32_t getRandomAudioExampleIDForLevel() const;
    uint32_t getRandomCounterSuffix() const;
    std::vector<std::string> getCounterDescription(uint32_t id) const;
    uint64_t getRandomNumber() const;
    std::string getNumberString(uint64_t number) const;
    uint64_t getNumberFromKanjiString(const std::string &number) const;
    std::vector<std::string> getRandomTranslation(uint32_t numTranslations = 4) const;
    std::vector<std::string> getExamplesForWord(const std::string &word) const;
    std::vector<std::string> getWordTranslations(const std::string &word) const;
    std::vector<std::string> getWordReadings(const std::string &word) const;
    std::vector<std::string> prepareQuizTranslationsForWord(const std::string &word, uint32_t numTranslations = 4) const;
    std::vector<std::string> prepareQuizReadingsForWord(const std::string &word, uint32_t numTranslations = 4) const;
  };
}

// Issue #261: these declarations were previously hand-copied here with
// diverging enumerator values (Copula=2 vs the real 5) — an ODR violation
// that made the Lua-facing Copula constructor dispatch as IrregVerb.
// Include the real headers instead, exactly as this file already does for
// the stemmer.
#include "nihongo/grammar/inflector_base.hpp"
#include "nihongo/grammar/ichidan.hpp"
#include "nihongo/grammar/godan.hpp"
#include "nihongo/grammar/adjective.hpp"
#include "nihongo/grammar/adverb.hpp"
#include "nihongo/grammar/copula.hpp"