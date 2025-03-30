#pragma once
#include <memory>

#include "dict_search.hpp"
#include "search_request.hpp"
#include "kana_proc.hpp"
#include <functional>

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

/**
 * @namespace DictManagement
 * @brief Provides functions for managing various linguistic and dictionary-related databases.
 *
 * This namespace includes functions to update, reindex, and remove dictionaries, as well as
 * check the status of specific dictionary components. It supports operations on Kanji data,
 * JMDict, Tatoeba, JLPT dictionaries, UniDic, and WordNet synonyms.
 */

/**
 * @brief Updates all databases with optional progress reporting.
 * @param progressCallback A callback function to report progress (default is nullptr).
 * @return True if the update was successful, false otherwise.
 */
namespace DictManagement
{
  bool updateDatabases(ProgressCallback progressCallback = nullptr);

  /**
   * @brief Reindexes all databases.
   * @return True if the reindexing was successful, false otherwise.
   */
  bool reindexDatabases();

  /**
   * @brief Removes all dictionaries.
   * @return True if the removal was successful, false otherwise.
   */
  bool removeDictionaries();

  /**
   * @brief Updates Kanji data.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateKanji(bool force = false);

  /**
   * @brief Updates KanjiVG data.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateKanjiVG(bool force = false);

  /**
   * @brief Updates the JMDict dictionary.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateJmDict(bool force = false);

  /**
   * @brief Updates the Tatoeba dictionary.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateTatoebaDict(bool force = false);

  /**
   * @brief Updates Tatoeba audio data.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateTatoebaAudio(bool force = false);

  /**
   * @brief Updates the JLPT dictionary.
   * @return True if the update was successful, false otherwise.
   */
  bool updateJLPTdict();

  /**
   * @brief Updates the UniDic dictionary.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateUniDic(bool force = false);

  /**
   * @brief Updates WordNet synonyms.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateWordNetSynonyms(bool force = false);

  /**
   * @brief Updates a specific dictionary by name.
   * @param dictName The name of the dictionary to update.
   * @param force If true, forces the update even if data is up-to-date (default is false).
   * @return True if the update was successful, false otherwise.
   */
  bool updateOneDictionary(const std::string &dictName, bool force = false);

  /**
   * @brief Checks if the KanjiVG data is empty.
   * @return True if the KanjiVG data is empty, false otherwise.
   */
  bool isKanjiVGEmpty();

  /**
   * @brief Checks if the Kanji data is empty.
   * @return True if the Kanji data is empty, false otherwise.
   */
  bool isKanjiEmpty();

  /**
   * @brief Checks if the JMDict dictionary is empty.
   * @return True if the JMDict dictionary is empty, false otherwise.
   */
  bool isJmDictEmpty();

  /**
   * @brief Checks if the Tatoeba dictionary is empty.
   * @return True if the Tatoeba dictionary is empty, false otherwise.
   */
  bool isTatoebaDictEmpty();

  /**
   * @brief Checks if the Tatoeba audio data is empty.
   * @return True if the Tatoeba audio data is empty, false otherwise.
   */
  bool isTatoebaAudioEmpty();

  /**
   * @brief Checks if the JLPT dictionary is empty.
   * @return True if the JLPT dictionary is empty, false otherwise.
   */
  bool isJLPTdictEmpty();

  /**
   * @brief Checks if the UniDic dictionary is empty.
   * @return True if the UniDic dictionary is empty, false otherwise.
   */
  bool isUniDicEmpty();

  /**
   * @brief Checks if the WordNet synonyms data is empty.
   * @return True if the WordNet synonyms data is empty, false otherwise.
   */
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

    JlptTraining(uint32_t level = 0);
    JlptTraining(const JlptTraining &) = delete;
    JlptTraining &operator=(const JlptTraining &) = delete;

    std::string getRandomWord();
    std::string getRandomKanaWord(uint32_t len, float hiraganaPercentage = 0.5f);
    std::string getRandomRomajiWord(uint32_t len);
    std::string getRandomKirijiWord(uint32_t len);
    std::string getRandomExampleForWord(const std::string &word);
    uint32_t getRandomExampleIDForLevel();
    uint32_t getRandomAudioExampleIDForLevel();
    uint32_t getRandomCounterSuffix();
    std::vector<std::string> getCounterDescription(uint32_t id);
    uint64_t getRandomNumber();
    std::string getNumberString(uint64_t number);
    uint64_t getNumberFromKanjiString(const std::string &number);
    std::vector<std::string> getRandomTranslation(uint32_t numTranslations = 4);
    std::vector<std::string> getExamplesForWord(const std::string &word);
    std::vector<std::string> getWordTranslations(const std::string &word);
    std::vector<std::string> getWordReadings(const std::string &word);
    std::vector<std::string> prepareQuizTranslationsForWord(const std::string &word, uint32_t numTranslations = 4);
    std::vector<std::string> prepareQuizReadingsForWord(const std::string &word, uint32_t numTranslations = 4);
  };
}

namespace Grammar
{
  enum class InflectorType
  {
    Ichidan,
    Godan,
    Copula,
    Adjective,
    Adverb,
  };

  class BaseInflector
  {
  protected:
    BaseInflector(InflectorType type);

  public:
    using Ptr = std::unique_ptr<BaseInflector>;

    BaseInflector(const BaseInflector &) = delete;
    BaseInflector &operator=(const BaseInflector &) = delete;

    BaseInflector &setPlainForm(const std::string &plainForm);
    BaseInflector &presentNegative();
    BaseInflector &presentPlain();
    BaseInflector &pastPlain();
    BaseInflector &pastNegative();
    BaseInflector &presentNegativeContinous();
    BaseInflector &presumptiveVolitional();
    BaseInflector &pastPresumptive();
    BaseInflector &passive();
    BaseInflector &potential();
    BaseInflector &causative();
    BaseInflector &causativePassive();
    BaseInflector &imperative();
    BaseInflector &politeForm();
    BaseInflector &desire();
    BaseInflector &easyToDo();
    BaseInflector &difficultyToDo();
    BaseInflector &excessiveness();
    BaseInflector &simultaneous();
    BaseInflector &politeImparative();

    std::string getResult();
  };

  class IchidanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<IchidanInflector>;

    IchidanInflector() : BaseInflector(InflectorType::Ichidan) {}

    IchidanInflector(const IchidanInflector &) = delete;
    IchidanInflector &operator=(const IchidanInflector &) = delete;
  };

  class GodanInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<GodanInflector>;

    GodanInflector() : BaseInflector(InflectorType::Godan) {}

    GodanInflector(const GodanInflector &) = delete;
    GodanInflector &operator=(const GodanInflector &) = delete;
  };

  class CopulaInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<CopulaInflector>;

    CopulaInflector() : BaseInflector(InflectorType::Copula) {}

    CopulaInflector(const CopulaInflector &) = delete;
    CopulaInflector &operator=(const CopulaInflector &) = delete;
  };

  class AdjectiveInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdjectiveInflector>;

    AdjectiveInflector() : BaseInflector(InflectorType::Adjective) {}

    AdjectiveInflector(const AdjectiveInflector &) = delete;
    AdjectiveInflector &operator=(const AdjectiveInflector &) = delete;
  };

  class AdverbInflector : public BaseInflector
  {
  public:
    using Ptr = std::unique_ptr<AdverbInflector>;

    AdverbInflector() : BaseInflector(InflectorType::Adverb) {}

    AdverbInflector(const AdverbInflector &) = delete;
    AdverbInflector &operator=(const AdverbInflector &) = delete;
  };

  class AnyInflector
  {
  public:
    AnyInflector(const std::string &plainForm);
    BaseInflector::Ptr createInflector();

  private:
    std::string plainForm_;
  };
}