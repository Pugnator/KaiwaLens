#include "gtest/gtest.h"
#include <string>
#include "waka.hpp"

namespace
{
  using namespace DictManagement;

  TEST(Update, updateDatabases)
  {
    EXPECT_TRUE(updateDatabases());
  }

  TEST(Update, reindexDatabases)
  {
    EXPECT_TRUE(reindexDatabases());
  }

  TEST(Update, updateKanji)
  {
    EXPECT_TRUE(updateKanji());
  }

  TEST(Update, updateKanjiVG)
  {
    EXPECT_TRUE(updateKanjiVG());
  }

  TEST(Update, updateJmDict)
  {
    EXPECT_TRUE(updateJmDict());
  }

  TEST(Update, updateTatoebaDict)
  {
    EXPECT_TRUE(updateTatoebaDict());
  }

  TEST(Update, updateTatoebaAudio)
  {
    EXPECT_TRUE(updateTatoebaAudio());
  }

  TEST(Update, updateJLPTdict)
  {
    EXPECT_TRUE(updateJLPTdict());
  }

  TEST(Update, updateWordNetSynonyms)
  {
    EXPECT_TRUE(updateWordNetSynonyms());
  }

  TEST(Update, removeDictionaries)
  {
    EXPECT_TRUE(removeDictionaries());
  }

  TEST(Update, isKanjiVGEmpty)
  {
    EXPECT_FALSE(isKanjiVGEmpty());
  }

  TEST(Update, isKanjiEmpty)
  {
    EXPECT_FALSE(isKanjiEmpty());
  }

  TEST(Update, isJmDictEmpty)
  {
    EXPECT_FALSE(isJmDictEmpty());
  }

  TEST(Update, isTatoebaDictEmpty)
  {
    EXPECT_FALSE(isTatoebaDictEmpty());
  }

  TEST(Update, isJLPTdictEmpty)
  {
    EXPECT_FALSE(isJLPTdictEmpty());
  }

} // namespace