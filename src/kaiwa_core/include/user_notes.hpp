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

KAIWA_API bool notesAddWord(const uint32_t jmid, int64_t userId);
KAIWA_API bool notesRmWord(const uint32_t jmid, int64_t userId);
KAIWA_API bool notesAddKanji(const uint32_t kanjiId, int64_t userId);
KAIWA_API bool notesRmKanji(const uint32_t kanjiId, int64_t userId);
KAIWA_API bool notesAddSentence(const uint32_t tatoebaId, int64_t userId);
KAIWA_API bool notesRmSentence(const uint32_t tatoebaId, int64_t userId);
KAIWA_API bool notesIsWordAdded(const uint32_t jmid, int64_t userId);
KAIWA_API bool notesIsKanjiAdded(const uint32_t kanjiId, int64_t userId);
KAIWA_API bool notesIsSentenceAdded(const uint32_t tatoebaId, int64_t userId);

KAIWA_API void notesWordNotesListClear(int64_t userId);
KAIWA_API void notesKanjiNotesListClear(int64_t userId);
KAIWA_API void notesSentenceNotesListClear(int64_t userId);

KAIWA_API bool notesExportWordList(int64_t userId, const std::string &filename);
KAIWA_API bool notesExportKanjiList(int64_t userId, const std::string &filename);
KAIWA_API bool notesExportSentenceList(int64_t userId, const std::string &filename);
KAIWA_API bool notesImportWordList(int64_t userId, const std::string &filename);
KAIWA_API bool notesImportKanjiList(int64_t userId, const std::string &filename);
KAIWA_API bool notesImportSentenceList(int64_t userId, const std::string &filename);
KAIWA_API std::vector<uint32_t> notesGetUserWordNotesList(int64_t userId);
KAIWA_API std::vector<uint32_t> notesGetUserKanjiNotesList(int64_t userId);
KAIWA_API std::vector<uint32_t> notesGetUserSentenceNotesList(int64_t userId);
} // namespace Notes