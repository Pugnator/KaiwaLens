#include "gtest/gtest.h"
#include "dicts/user_notes.hpp"

namespace
{
  class UserNotesTest : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      notes = std::make_unique<Notes::UserNotes>();
    }

    std::unique_ptr<Notes::UserNotes> notes;
  };

  TEST_F(UserNotesTest, Clear)
  {
    EXPECT_NO_FATAL_FAILURE(notes->wordNotesListClear());
    EXPECT_NO_FATAL_FAILURE(notes->kanjiNotesListClear());
    EXPECT_NO_FATAL_FAILURE(notes->sentenceNotesListClear());
  }

  TEST_F(UserNotesTest, AddRemove)
  {
    EXPECT_TRUE(notes->addWord(1));
    EXPECT_TRUE(notes->isWordAdded(1));
    EXPECT_TRUE(notes->addKanji(1));
    EXPECT_TRUE(notes->isKanjiAdded(1));
    EXPECT_TRUE(notes->addSentence(1));
    EXPECT_TRUE(notes->isSentenceAdded(1));
    EXPECT_TRUE(notes->rmWord(1));
    EXPECT_FALSE(notes->isWordAdded(1));
    EXPECT_TRUE(notes->rmKanji(1));
    EXPECT_FALSE(notes->isKanjiAdded(1));
    EXPECT_TRUE(notes->rmSentence(1));
    EXPECT_FALSE(notes->isSentenceAdded(1));
  }

}