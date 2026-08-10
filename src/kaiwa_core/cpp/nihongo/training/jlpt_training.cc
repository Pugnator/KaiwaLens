#include "nihongo/training/jlpt_training.hpp"
#include "luabind/lua_facade.hpp"
#include "logger/log.hpp"

namespace Training
{
class JlptTraining::Impl
{
  public:
    explicit Impl(unsigned level) : level_(level)
    {
    }

    std::string getRandomWord()
    {
        try
        {
            std::string word = facade_->callMethod<std::string>("getRandomWord", level_);
            return word;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    std::string getRandomExampleForWord(const std::string &word)
    {
        try
        {
            std::string example = facade_->callMethod<std::string>("getRandomExampleForWord", word);
            return example;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    uint32_t getRandomExampleForLevel()
    {
        try
        {
            return facade_->callMethod<uint32_t>("getRandomExampleForLevel", level_);
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return 0;
        }
    }

    uint32_t getRandomAudioExampleIDForLevel()
    {
        try
        {
            return facade_->callMethod<uint32_t>("getRandomAudioExampleIDForLevel", level_);
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return 0;
        }
    }

    std::vector<std::string> getExamplesForWord(const std::string &word)
    {
        try
        {
            std::vector<std::string> examples =
                facade_->callMethod<std::vector<std::string>>("getExamplesForWord", word);
            return examples;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::vector<std::string> getWordTranslations(const std::string &word)
    {
        try
        {
            std::vector<std::string> words = facade_->callMethod<std::vector<std::string>>("getWordTranslations", word);
            return words;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::vector<std::string> getRandomTranslation(unsigned numTranslations)
    {
        try
        {
            std::vector<std::string> words =
                facade_->callMethod<std::vector<std::string>>("getRandomTranslation", numTranslations);
            return words;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::vector<std::string> prepareQuizTranslationsForWord(const std::string &word, unsigned numTranslations)
    {
        try
        {
            std::vector<std::string> words =
                facade_->callMethod<std::vector<std::string>>("prepareQuizTranslationsForWord", word, numTranslations);
            return words;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::string getRandomKanaWord(unsigned len, float hiraganaPercentage)
    {
        try
        {
            std::string word = facade_->callMethod<std::string>("getRandomKanaWord", len, hiraganaPercentage);
            return word;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    std::string getRandomRomajiWord(unsigned len)
    {
        try
        {
            std::string word = facade_->callMethod<std::string>("getRandomRomajiWord", len);
            return word;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    std::string getRandomKirijiWord(unsigned len)
    {
        try
        {
            std::string word = facade_->callMethod<std::string>("getRandomKirijiWord", len);
            return word;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    std::vector<std::string> prepareQuizReadingsForWord(const std::string &word, unsigned numTranslations)
    {
        try
        {
            std::vector<std::string> words =
                facade_->callMethod<std::vector<std::string>>("prepareQuizReadingsForWord", word, numTranslations);
            return words;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::vector<std::string> getWordReadings(const std::string &word)
    {
        try
        {
            std::vector<std::string> words = facade_->callMethod<std::vector<std::string>>("getWordReadings", word);
            return words;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

    std::string getNumberString(uint64_t number)
    {
        try
        {
            std::string numString = facade_->callMethod<std::string>("getNumberString", number);
            return numString;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::string();
        }
    }

    uint64_t getNumberFromKanjiString(const std::string &number)
    {
        try
        {
            uint64_t num = facade_->callMethod<uint64_t>("getNumberFromKanjiString", number);
            return num;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return 0;
        }
    }

    uint64_t getRandomNumber()
    {
        try
        {
            uint64_t num = facade_->callMethod<uint64_t>("getRandomNumber");
            return num;
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return 0;
        }
    }

    uint32_t getRandomCounterSuffix()
    {
        try
        {
            return facade_->callMethod<uint32_t>("getRandomCounterSuffix");
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return 0;
        }
    }

    std::vector<std::string> getCounterDescription(uint32_t id)
    {
        try
        {
            return facade_->callMethod<std::vector<std::string>>("getCounterDescription", id);
        }
        catch (const LuaScripting::LuaException &e)
        {
            LOG_EXCEPTION("Exception", e);
            return std::vector<std::string>();
        }
    }

  private:
    LuaScripting::LuaTableFacade::Ptr facade_ = std::make_unique<LuaScripting::LuaTableFacade>("JlptTraining");
    unsigned level_;
};

JlptTraining::JlptTraining(unsigned level) : pimpl_(std::make_unique<Impl>(level))
{
}

// Out of line where Impl is complete (see header).
JlptTraining::~JlptTraining() = default;

std::string JlptTraining::getRandomWord() const
{
    return pimpl_->getRandomWord();
}

std::string JlptTraining::getRandomExampleForWord(const std::string &word) const
{
    return pimpl_->getRandomExampleForWord(word);
}

uint32_t JlptTraining::getRandomExampleIDForLevel() const
{
    return pimpl_->getRandomExampleForLevel();
}

uint32_t JlptTraining::getRandomAudioExampleIDForLevel() const
{
    return pimpl_->getRandomAudioExampleIDForLevel();
}

std::vector<std::string> JlptTraining::getExamplesForWord(const std::string &word) const
{
    return pimpl_->getExamplesForWord(word);
}

std::vector<std::string> JlptTraining::getWordTranslations(const std::string &word) const
{
    return pimpl_->getWordTranslations(word);
}

std::vector<std::string> JlptTraining::getRandomTranslation(unsigned numTranslations) const
{
    return pimpl_->getRandomTranslation(numTranslations);
}

std::vector<std::string> JlptTraining::prepareQuizTranslationsForWord(const std::string &word,
                                                                      unsigned numTranslations) const
{
    return pimpl_->prepareQuizTranslationsForWord(word, numTranslations);
}

std::string JlptTraining::getRandomKanaWord(unsigned len, float hiraganaPercentage /*= 0.5f*/) const
{
    return pimpl_->getRandomKanaWord(len, hiraganaPercentage);
}

std::string JlptTraining::getRandomRomajiWord(unsigned len) const
{
    return pimpl_->getRandomRomajiWord(len);
}

std::string JlptTraining::getRandomKirijiWord(unsigned len) const
{
    return pimpl_->getRandomKirijiWord(len);
}

std::vector<std::string> JlptTraining::getWordReadings(const std::string &word) const
{
    return pimpl_->getWordReadings(word);
}

std::vector<std::string> JlptTraining::prepareQuizReadingsForWord(const std::string &word,
                                                                  unsigned numReadings /*= 4*/) const
{
    return pimpl_->prepareQuizReadingsForWord(word, numReadings);
}

std::string JlptTraining::getNumberString(uint64_t number) const
{
    return pimpl_->getNumberString(number);
}

uint64_t JlptTraining::getNumberFromKanjiString(const std::string &number) const
{
    return pimpl_->getNumberFromKanjiString(number);
}

uint64_t JlptTraining::getRandomNumber() const
{
    return pimpl_->getRandomNumber();
}

uint32_t JlptTraining::getRandomCounterSuffix() const
{
    return pimpl_->getRandomCounterSuffix();
}

std::vector<std::string> JlptTraining::getCounterDescription(uint32_t id) const
{
    return pimpl_->getCounterDescription(id);
}

} // namespace Training
