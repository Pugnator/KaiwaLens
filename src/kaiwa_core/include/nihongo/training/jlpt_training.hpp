#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "kaiwa_api.hpp"

namespace Training
{
class JlptTraining
{
  public:
    using Ptr = std::unique_ptr<JlptTraining>;

    KAIWA_API explicit JlptTraining(uint32_t level = 0);
    // Declared so TUs that only see this header can delete the object: the
    // implicit inline destructor would need Impl complete (#301).
    KAIWA_API ~JlptTraining();
    KAIWA_API JlptTraining(const JlptTraining &) = delete;
    KAIWA_API JlptTraining &operator=(const JlptTraining &) = delete;

    KAIWA_API std::string getRandomWord() const;
    KAIWA_API std::string getRandomKanaWord(uint32_t len, float hiraganaPercentage = 0.5f) const;
    KAIWA_API std::string getRandomRomajiWord(uint32_t len) const;
    KAIWA_API std::string getRandomKirijiWord(uint32_t len) const;
    KAIWA_API std::string getRandomExampleForWord(const std::string &word) const;
    KAIWA_API uint32_t getRandomExampleIDForLevel() const;
    KAIWA_API uint32_t getRandomAudioExampleIDForLevel() const;

    KAIWA_API uint64_t getRandomNumber() const;
    KAIWA_API uint32_t getRandomCounterSuffix() const;
    KAIWA_API std::vector<std::string> getCounterDescription(uint32_t id) const;
    KAIWA_API std::string getNumberString(uint64_t number) const;
    KAIWA_API uint64_t getNumberFromKanjiString(const std::string &number) const;

    KAIWA_API std::vector<std::string> getRandomTranslation(uint32_t numTranslations = 4) const;
    KAIWA_API std::vector<std::string> getExamplesForWord(const std::string &word) const;
    KAIWA_API std::vector<std::string> getWordTranslations(const std::string &word) const;
    KAIWA_API std::vector<std::string> getWordReadings(const std::string &word) const;
    KAIWA_API std::vector<std::string> prepareQuizTranslationsForWord(const std::string &word,
                                                                      uint32_t numTranslations = 4) const;
    KAIWA_API std::vector<std::string> prepareQuizReadingsForWord(const std::string &word,
                                                                  uint32_t numTranslations = 4) const;

  private:
    class Impl;
    std::unique_ptr<Impl> pimpl_;
};
} // namespace Training
