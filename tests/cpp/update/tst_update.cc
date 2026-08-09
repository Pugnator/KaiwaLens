/**
 * @file tst_update.cc
 * @brief Dictionary updater tests.
 *
 * ⚠ These are DESTRUCTIVE: each one calls removeDictionaries(), wiping the
 * real corpus at %APPDATA%/KaiwaLens/db/corpus.db3, then re-downloads
 * hundreds of megabytes. Running the full suite therefore used to destroy a
 * developer's dictionaries as a side effect (issue #288).
 *
 * They now require an explicit opt-in:
 *   KAIWA_TEST_ALLOW_DICT_UPDATE=1 ./cpp_tests --gtest_filter=Update.*
 * and should be run against a throwaway corpus, not a working one.
 */

#include "gtest/gtest.h"
#include <string>
#include "kaiwalens.hpp"
#include "../dict_requirements.hpp"

namespace
{
  using namespace DictManagement;

  TEST(Update, updateKanji)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiEmpty());
    EXPECT_TRUE(updateKanji(true));
    EXPECT_FALSE(isKanjiEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiEmpty());
  }

  TEST(Update, updateKanjiVG)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiVGEmpty());
    EXPECT_TRUE(updateKanjiVG(true));
    EXPECT_FALSE(isKanjiVGEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isKanjiVGEmpty());
  }

  TEST(Update, updateJmDict)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJmDictEmpty());
    EXPECT_TRUE(updateJmDict(true));
    EXPECT_FALSE(isJmDictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJmDictEmpty());
  }

  TEST(Update, updateTatoebaDict)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaDictEmpty());
    EXPECT_TRUE(updateTatoebaDict(true));
    EXPECT_FALSE(isTatoebaDictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaDictEmpty());
  }

  TEST(Update, updateTatoebaAudio)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(updateTatoebaAudio(true));
    EXPECT_FALSE(isTatoebaAudioEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isTatoebaAudioEmpty());
  }

  TEST(Update, updateJLPTdict)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJLPTdictEmpty());
    EXPECT_TRUE(updateJLPTdict());
    EXPECT_FALSE(isJLPTdictEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isJLPTdictEmpty());
  }

  TEST(Update, updateUniDic)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isUniDicEmpty());
    EXPECT_TRUE(updateUniDic(true));
    EXPECT_FALSE(isUniDicEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isUniDicEmpty());
  }

  TEST(Update, updateWordNetSynonyms)
  {
    KAIWA_SKIP_WITHOUT_MUTATION_OPT_IN();
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(updateWordNetSynonyms(true));
    EXPECT_FALSE(isWordNetSynonymsEmpty());
    EXPECT_TRUE(removeDictionaries());
    EXPECT_TRUE(isWordNetSynonymsEmpty());
  }

} // namespace