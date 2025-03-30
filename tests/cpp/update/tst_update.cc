#include "gtest/gtest.h"
#include <string>
#include "kaiwalens.hpp"

namespace
{
  using namespace DictManagement;

  TEST(Update, updateKanji)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiEmpty());
    EXPECT_TRUE(updateKanji(true));
    EXPECT_FALSE(isKanjiEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiEmpty());
  }

  TEST(Update, updateKanjiVG)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiVGEmpty());
    EXPECT_TRUE(updateKanjiVG(true));
    EXPECT_FALSE(isKanjiVGEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiVGEmpty());
  }

  TEST(Update, updateJmDict)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJmDictEmpty());
    EXPECT_TRUE(updateJmDict(true));
    EXPECT_FALSE(isJmDictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJmDictEmpty());
  }

  TEST(Update, updateTatoebaDict)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaDictEmpty());
    EXPECT_TRUE(updateTatoebaDict(true));
    EXPECT_FALSE(isTatoebaDictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaDictEmpty());
  }

  TEST(Update, updateTatoebaAudio)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(updateTatoebaAudio(true));
    EXPECT_FALSE(isTatoebaAudioEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaAudioEmpty());
  }

  TEST(Update, updateJLPTdict)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJLPTdictEmpty());
    EXPECT_TRUE(updateJLPTdict());
    EXPECT_FALSE(isJLPTdictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJLPTdictEmpty());
  }

  TEST(Update, updateUniDic)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isUniDicEmpty());
    EXPECT_TRUE(updateUniDic(true));
    EXPECT_FALSE(isUniDicEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isUniDicEmpty());
  }

  TEST(Update, updateWordNetSynonyms)
  {
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(updateWordNetSynonyms(true));
    EXPECT_FALSE(isWordNetSynonymsEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isWordNetSynonymsEmpty());
  }

} // namespace