#include "gtest/gtest.h"
#include "nihongo/dict_search.hpp"

namespace
{
  class DictSearchTest : public ::testing::Test
  {
  protected:
    void SetUp() override
    {
      search = std::make_unique<Search::DictSearch>();
    }

    std::unique_ptr<Search::DictSearch> search;
  };

  // Test case for gloss_by_id method
  TEST_F(DictSearchTest, GlossByIdTest)
  {
    const uint32_t id = 1629600;
    auto glosses = search->jmdict->gloss_by_id(id);
    EXPECT_FALSE(glosses.empty()); // Assuming non-empty glosses
  }

  // Test case for reading_by_id method
  TEST_F(DictSearchTest, ReadingByIdTest)
  {
    const uint32_t id = 1629600;
    auto results = search->jmdict->reading_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  // Test case for relevantInfo_by_id method
  TEST_F(DictSearchTest, MiscByIdTest)
  {
    const uint32_t id = 2756650;
    auto results = search->jmdict->relevantInfo_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  // Test case for sense_info_by_id method
  TEST_F(DictSearchTest, SenseByIdTest)
  {
    const uint32_t id = 2800260;
    auto results = search->jmdict->sense_info_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  // Test case for kanji_by_id method
  TEST_F(DictSearchTest, KanjiByIdTest)
  {
    const uint32_t id = 1629600;
    auto results = search->jmdict->kanji_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  // Test case for pos_by_id method
  TEST_F(DictSearchTest, PosByIdTest)
  {
    const uint32_t id = 1629600;
    auto results = search->jmdict->pos_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  // Test case for cross_refs_by_id method
  TEST_F(DictSearchTest, CrossRefByIdTest)
  {
    /*
    奉仕・2 2811330

    護摩・ごま 2811400
    */
    uint32_t id = 2811330;
    auto results = search->jmdict->cross_refs_by_id(id);
    EXPECT_FALSE(results.empty());
    id = 2811400;
    results = search->jmdict->cross_refs_by_id(id);
    EXPECT_FALSE(results.empty());
  }

  TEST_F(DictSearchTest, IdByKanjiTest)
  {
    std::string_view word = "鯛焼き";
    auto ids = search->jmdict->id_by_kanji(word);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByReadingTest)
  {
    std::string_view word = "たいやき";
    auto ids = search->jmdict->id_by_reading(word);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByGlossaryTest)
  {
    std::string_view word = "delicious";
    auto ids = search->jmdict->id_by_glossary(word);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByFieldTest)
  {
    std::string_view field = "food";
    auto ids = search->jmdict->id_by_fieldOfApplication(field);
    EXPECT_TRUE(ids.empty());
    field = "Buddhism";
    ids = search->jmdict->id_by_fieldOfApplication(field);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByPosTest)
  {
    std::string_view pos = "noun (common) (futsuumeishi)";
    auto ids = search->jmdict->id_by_pos(pos);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByMiscTest)
  {
    std::string_view misc = "abbr";
    auto ids = search->jmdict->id_by_relevantInfo(misc);
    EXPECT_TRUE(ids.empty());
    misc = "onomatopoeic or mimetic word";
    ids = search->jmdict->id_by_relevantInfo(misc);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByDialectTest)
  {
    std::string_view dialect = "Kansai";
    auto ids = search->jmdict->id_by_dialect(dialect);
    EXPECT_TRUE(ids.empty());
    dialect = "Kansai-ben";
    ids = search->jmdict->id_by_dialect(dialect);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, AllKanjiIDsTest)
  {
    auto ids = search->kanjidict->all_ids();
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByKanjiGradeTest)
  {
    auto ids = search->kanjidict->ids_by_grade(1);
    EXPECT_FALSE(ids.empty());
  }

  TEST_F(DictSearchTest, IdByKanjiFreqTest)
  {
    auto ids = search->kanjidict->ids_by_freq(500);
    EXPECT_FALSE(ids.empty());
  }

}