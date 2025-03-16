#pragma once

#include <memory>
#include <vector>
#include <SQLiteCpp/SQLiteCpp.h>
#include "kaiwa_api.hpp"

namespace Notes
{
  class UserNotes
  {
  public:
    using Ptr = std::shared_ptr<UserNotes>;
    UserNotes();
    ~UserNotes() = default;

    bool addWord(const uint32_t jmid, int64_t userId);
    bool rmWord(const uint32_t jmid, int64_t userId);
    bool addKanji(const uint32_t kanjiId, int64_t userId);
    bool rmKanji(const uint32_t kanjiId, int64_t userId);
    bool addSentence(const uint32_t tatoebaId, int64_t userId);
    bool rmSentence(const uint32_t tatoebaId, int64_t userId);
    bool isWordAdded(const uint32_t jmid, int64_t userId);
    bool isKanjiAdded(const uint32_t kanjiId, int64_t userId);
    bool isSentenceAdded(const uint32_t tatoebaId, int64_t userId);

    void wordNotesListClear(int64_t userId);
    void kanjiNotesListClear(int64_t userId);
    void sentenceNotesListClear(int64_t userId);

    bool exportWordList(int64_t userId, const std::string &filename);
    bool exportKanjiList(int64_t userId, const std::string &filename);
    bool exportSentenceList(int64_t userId, const std::string &filename);
    bool importWordList(int64_t userId, const std::string &filename);
    bool importKanjiList(int64_t userId, const std::string &filename);
    bool importSentenceList(int64_t userId, const std::string &filename);

    std::vector<uint32_t> getUserWordNotesList(int64_t userId);
    std::vector<uint32_t> getUserKanjiNotesList(int64_t userId);
    std::vector<uint32_t> getUserSentenceNotesList(int64_t userId);

  private:
    std::shared_ptr<SQLite::Database> db;
  };

  bool KAIWA_API notesAddWord(const uint32_t jmid, int64_t userId);
  bool KAIWA_API notesRmWord(const uint32_t jmid, int64_t userId);
  bool KAIWA_API notesAddKanji(const uint32_t kanjiId, int64_t userId);
  bool KAIWA_API notesRmKanji(const uint32_t kanjiId, int64_t userId);
  bool KAIWA_API notesAddSentence(const uint32_t tatoebaId, int64_t userId);
  bool KAIWA_API notesRmSentence(const uint32_t tatoebaId, int64_t userId);
  bool KAIWA_API notesIsWordAdded(const uint32_t jmid, int64_t userId);
  bool KAIWA_API notesIsKanjiAdded(const uint32_t kanjiId, int64_t userId);
  bool KAIWA_API notesIsSentenceAdded(const uint32_t tatoebaId, int64_t userId);

  void KAIWA_API notesWordNotesListClear(int64_t userId);
  void KAIWA_API notesKanjiNotesListClear(int64_t userId);
  void KAIWA_API notesSentenceNotesListClear(int64_t userId);

  bool KAIWA_API notesExportWordList(int64_t userId, const std::string &filename);
  bool KAIWA_API notesExportKanjiList(int64_t userId, const std::string &filename);
  bool KAIWA_API notesExportSentenceList(int64_t userId, const std::string &filename);
  bool KAIWA_API notesImportWordList(int64_t userId, const std::string &filename);
  bool KAIWA_API notesImportKanjiList(int64_t userId, const std::string &filename);
  bool KAIWA_API notesImportSentenceList(int64_t userId, const std::string &filename);
  std::vector<uint32_t> KAIWA_API notesGetUserWordNotesList(int64_t userId);
  std::vector<uint32_t> KAIWA_API notesGetUserKanjiNotesList(int64_t userId);
  std::vector<uint32_t> KAIWA_API notesGetUserSentenceNotesList(int64_t userId);
}