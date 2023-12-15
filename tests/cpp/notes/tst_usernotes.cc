#include "gtest/gtest.h"
#include "waka.hpp"

namespace
{
  using namespace Notes;

  TEST(NotesManager, AddWord)
  {
    uint32_t jmid = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddWord(jmid, userId));
  }

  TEST(NotesManager, RemoveWord)
  {
    uint32_t jmid = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesRmWord(jmid, userId));
  }

  TEST(NotesManager, AddKanji)
  {
    uint32_t kanjiId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddKanji(kanjiId, userId));
  }

  TEST(NotesManager, RemoveKanji)
  {
    uint32_t kanjiId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesRmKanji(kanjiId, userId));
  }

  TEST(NotesManager, AddSentence)
  {
    uint32_t tatoebaId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddSentence(tatoebaId, userId));
  }

  TEST(NotesManager, RemoveSentence)
  {
    uint32_t tatoebaId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesRmSentence(tatoebaId, userId));
  }

  TEST(NotesManager, IsWordAdded)
  {
    uint32_t jmid = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddWord(jmid, userId));
    EXPECT_TRUE(notesIsWordAdded(jmid, userId));
  }

  TEST(NotesManager, IsKanjiAdded)
  {
    uint32_t kanjiId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddKanji(kanjiId, userId));
    EXPECT_TRUE(notesIsKanjiAdded(kanjiId, userId));
  }

  TEST(NotesManager, IsSentenceAdded)
  {
    uint32_t tatoebaId = 1;
    int64_t userId = 12345;
    EXPECT_TRUE(notesAddSentence(tatoebaId, userId));
    EXPECT_TRUE(notesIsSentenceAdded(tatoebaId, userId));
  }

  TEST(NotesManager, ClearWordNotesList)
  {
    int64_t userId = 12345;
    notesWordNotesListClear(userId);
    // Verify list is cleared
    // ...
  }

  TEST(NotesManager, ClearKanjiNotesList)
  {
    int64_t userId = 12345;
    notesKanjiNotesListClear(userId);
    // Verify list is cleared
    // ...
  }

  TEST(NotesManager, ClearSentenceNotesList)
  {
    int64_t userId = 12345;
    notesSentenceNotesListClear(userId);
    // Verify list is cleared
    // ...
  }

  TEST(NotesManager, ExportAndImportWordList)
  {
    int64_t userId = 12345;
    std::string filename = "test_word_list.txt";
    EXPECT_TRUE(notesExportWordList(userId, filename));
    EXPECT_TRUE(notesImportWordList(userId, filename));
    std::remove(filename.c_str());
  }

  TEST(NotesManager, GetUserWordNotesList)
  {
    int64_t userId = 12345;
    auto wordList = notesGetUserWordNotesList(userId);

    auto kanjiList = notesGetUserKanjiNotesList(userId);

    auto sentenceList = notesGetUserSentenceNotesList(userId);
  }
}