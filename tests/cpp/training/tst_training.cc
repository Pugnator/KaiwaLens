#include "gtest/gtest.h"
#include <string>
#include "waka.hpp"

using namespace Training;

class BasicTraining : public ::testing::Test
{
protected:
  void SetUp() override
  {
    DictManagement::updateJmDict();
    DictManagement::updateTatoebaDict();
    DictManagement::updateTatoebaAudio();
    training = std::make_unique<JlptTraining>();
  }

  JlptTraining::Ptr training;
};

namespace
{
  TEST_F(BasicTraining, Words)
  {
    std::string exampleWord = training->getRandomWord();
    EXPECT_FALSE(exampleWord.empty());
  }

  TEST_F(BasicTraining, KanaWords)
  {
    std::string exampleWord = training->getRandomKanaWord(5);
    EXPECT_FALSE(exampleWord.empty());
  }

  TEST_F(BasicTraining, RomajiWords)
  {
    std::string exampleWord = training->getRandomRomajiWord(5);
    EXPECT_FALSE(exampleWord.empty());
  }

  TEST_F(BasicTraining, KirijiWords)
  {
    std::string exampleWord = training->getRandomKirijiWord(5);
    EXPECT_FALSE(exampleWord.empty());
  }

  TEST_F(BasicTraining, Examples)
  {
    std::string exampleWord = training->getRandomExampleForWord("行く");
    EXPECT_FALSE(exampleWord.empty());
  }

  TEST_F(BasicTraining, ExampleIDs)
  {
    uint32_t exampleID = training->getRandomExampleIDForLevel();
    EXPECT_NE(exampleID, 0);
  }

  TEST_F(BasicTraining, AudioExampleIDs)
  {
    uint32_t exampleID = training->getRandomAudioExampleIDForLevel();
    EXPECT_NE(exampleID, 0);
  }

  TEST_F(BasicTraining, CounterSuffixes)
  {
    uint32_t counterSuffix = training->getRandomCounterSuffix();
    EXPECT_NE(counterSuffix, 0);
  }

  TEST_F(BasicTraining, CounterDescriptions)
  {
    std::vector<std::string> counterDescriptions = training->getCounterDescription(1);
    EXPECT_FALSE(counterDescriptions.empty());
  }

  TEST_F(BasicTraining, Numbers)
  {
    uint64_t number = training->getRandomNumber();
    EXPECT_NE(number, 0);
  }

  TEST_F(BasicTraining, NumberStrings)
  {
    uint64_t number = training->getRandomNumber();
    std::string numberString = training->getNumberString(number);
    EXPECT_FALSE(numberString.empty());
  }

  TEST_F(BasicTraining, NumberFromKanjiString)
  {
    uint64_t number = training->getRandomNumber();
    std::string numberString = training->getNumberString(number);
    uint64_t numberFromKanji = training->getNumberFromKanjiString(numberString);
    EXPECT_EQ(number, numberFromKanji);
  }

  TEST_F(BasicTraining, Translations)
  {
    std::vector<std::string> translations = training->getRandomTranslation();
    EXPECT_FALSE(translations.empty());
  }

  TEST_F(BasicTraining, ExamplesForWord)
  {
    std::vector<std::string> examples = training->getExamplesForWord("行く");
    EXPECT_FALSE(examples.empty());
  }

  TEST_F(BasicTraining, WordTranslations)
  {
    std::vector<std::string> translations = training->getWordTranslations("行く");
    EXPECT_FALSE(translations.empty());
  }

  TEST_F(BasicTraining, WordReadings)
  {
    std::vector<std::string> readings = training->getWordReadings("行く");
    EXPECT_FALSE(readings.empty());
  }

  TEST_F(BasicTraining, QuizTranslationsForWord)
  {
    std::vector<std::string> translations = training->prepareQuizTranslationsForWord("行く");
    EXPECT_FALSE(translations.empty());
  }

  TEST_F(BasicTraining, QuizReadingsForWord)
  {
    std::vector<std::string> readings = training->prepareQuizReadingsForWord("行く");
    EXPECT_FALSE(readings.empty());
  }
} // namespace