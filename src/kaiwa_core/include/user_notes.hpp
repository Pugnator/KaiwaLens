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

    bool addWord(const uint32_t jmid, int64_t userId) const;
    bool rmWord(const uint32_t jmid, int64_t userId) const;
    bool addKanji(const uint32_t kanjiId, int64_t userId) const;
    bool rmKanji(const uint32_t kanjiId, int64_t userId) const;
    bool addSentence(const uint32_t tatoebaId, int64_t userId) const;
    bool rmSentence(const uint32_t tatoebaId, int64_t userId) const;
    bool isWordAdded(const uint32_t jmid, int64_t userId) const;
    bool isKanjiAdded(const uint32_t kanjiId, int64_t userId) const;
    bool isSentenceAdded(const uint32_t tatoebaId, int64_t userId) const;

    void wordNotesListClear(int64_t userId) const;
    void kanjiNotesListClear(int64_t userId) const;
    void sentenceNotesListClear(int64_t userId) const;

    bool exportWordList(int64_t userId, const std::string &filename) const;
    bool exportKanjiList(int64_t userId, const std::string &filename) const;
    bool exportSentenceList(int64_t userId, const std::string &filename) const;
    bool importWordList(int64_t userId, const std::string &filename) const;
    bool importKanjiList(int64_t userId, const std::string &filename) const;
    bool importSentenceList(int64_t userId, const std::string &filename) const;

    std::vector<uint32_t> getUserWordNotesList(int64_t userId) const;
    std::vector<uint32_t> getUserKanjiNotesList(int64_t userId) const;
    std::vector<uint32_t> getUserSentenceNotesList(int64_t userId) const;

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