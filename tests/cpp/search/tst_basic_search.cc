#include "gtest/gtest.h"
#include "kaiwalens.hpp"

namespace
{
  class DictSearchTest : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      if (DictManagement::isKanjiEmpty())
      {
        DictManagement::updateKanji(true);
      }
      if (DictManagement::isJmDictEmpty())
      {
        DictManagement::updateJmDict(true);
      }
      if (DictManagement::isJLPTdictEmpty())
      {
        DictManagement::updateJLPTdict();
      }
      if (DictManagement::isTatoebaDictEmpty())
      {
        DictManagement::updateTatoebaDict(true);
      }
      if (DictManagement::isTatoebaAudioEmpty())
      {
        DictManagement::updateTatoebaAudio(true);
      }
      search = std::make_unique<Search::DictSearch>();
    }

    Search::DictSearch::Ptr search;
  };

  TEST_F(DictSearchTest, SearchKanji)
  {
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->kanjidict->all_ids().empty());
    EXPECT_FALSE(search->kanjidict->ids_by_grade(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_stroke_number(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_jlpt(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_freq(1).empty());

    EXPECT_FALSE(search->kanjidict->ids_in_string("人").empty());
    EXPECT_TRUE(search->kanjidict->ids_in_string("not a kanji").empty());
    EXPECT_FALSE(search->kanjidict->ids_in_string("漢字").empty());
    EXPECT_FALSE(search->kanjidict->ids_in_string("カタカナ人").empty());
    EXPECT_TRUE(search->kanjidict->ids_in_string("123ABC").empty());

    uint32_t id = search->kanjidict->id_by_literal(U'人');
    EXPECT_NE(id, 0);
    EXPECT_EQ(id, search->kanjidict->id_by_literal("人"));
    uint32_t code_point = search->kanjidict->code_point_by_id(id);
    EXPECT_EQ(search->kanjidict->id_by_code_point(code_point), id);
    EXPECT_EQ(code_point, U'人');
    EXPECT_EQ(search->kanjidict->stroke_number_by_id(id), 2);
    EXPECT_EQ(search->kanjidict->literal_by_id(id), "人");
    EXPECT_GT(search->kanjidict->jlpt_by_id(id), 0);
    EXPECT_FALSE(search->kanjidict->kun_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->on_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->meaning_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->nanori_by_id(id).empty());
  }

  TEST_F(DictSearchTest, SearchJmDict)
  {
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->jmdict->id_by_kanji("食べる").empty());
    EXPECT_TRUE(search->jmdict->id_by_kanji("絶対存在しない").empty());
    EXPECT_FALSE(search->jmdict->id_by_reading("たべる").empty());
    EXPECT_FALSE(search->jmdict->id_by_glossary("to eat").empty());
    EXPECT_TRUE(search->jmdict->id_by_glossary("nonexistentword").empty());
    EXPECT_FALSE(search->jmdict->id_by_fieldOfApplication("computing").empty());
    EXPECT_FALSE(search->jmdict->id_by_pos("unclassified").empty());
    EXPECT_FALSE(search->jmdict->id_by_relevantInfo("obsolete term").empty());
    EXPECT_FALSE(search->jmdict->id_by_dialect("Kansai-ben").empty());
  }

  TEST_F(DictSearchTest, SearchJLPT)
  {
    EXPECT_FALSE(search->jlpt->get_words(1).empty());
    EXPECT_FALSE(search->jlpt->get_voiced_words(1).empty());
    EXPECT_TRUE(search->jlpt->get_words(99999).empty());
    EXPECT_TRUE(search->jlpt->get_voiced_words(99999).empty());

    uint32_t sample_id = 1;
    std::string word = search->jlpt->get_word_by_id(sample_id);
    EXPECT_FALSE(word.empty());
    EXPECT_TRUE(search->jlpt->get_word_by_id(999999).empty());

    std::string test_word = "食べる";
    uint32_t id = search->jlpt->get_id_by_word(test_word);
    EXPECT_NE(id, 0);
    EXPECT_EQ(search->jlpt->get_id_by_word("notaword"), 0);

    if (id != 0)
    {
      EXPECT_EQ(search->jlpt->get_word_by_id(id), test_word);
    }
  }

  TEST_F(DictSearchTest, SearchVG)
  {
    ASSERT_NE(search, nullptr);
  }

  TEST_F(DictSearchTest, SearchTatoeba)
  {
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->example->examples_for_plain_form("為る").empty());
    EXPECT_FALSE(search->example->voiced_examples_for_plain_form("為る").empty());
    EXPECT_TRUE(search->example->examples_for_plain_form("nonexistentword").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_plain_form("nonexistentword").empty());
    EXPECT_FALSE(search->example->examples_for_reading("する").empty());
    EXPECT_FALSE(search->example->voiced_examples_for_reading("する").empty());
    EXPECT_TRUE(search->example->examples_for_reading("nonexistentword").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_reading("nonexistentword").empty());
    EXPECT_FALSE(search->example->examples_for_inflected_form("した").empty());
    EXPECT_FALSE(search->example->voiced_examples_for_inflected_form("した").empty());
    EXPECT_TRUE(search->example->examples_for_inflected_form("nonexistentword").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_inflected_form("nonexistentword").empty());
    constexpr uint32_t kSampleTatoebaIdWithAudio = 77409;
    EXPECT_FALSE(search->example->tatoeba_example(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_example(999999).empty());
    EXPECT_FALSE(search->example->tatoeba_translation_eng(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_translation_eng(999999).empty());
    EXPECT_FALSE(search->example->tatoeba_translation_rus(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_translation_rus(999999).empty());
  }
}
