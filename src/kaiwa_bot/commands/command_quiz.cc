#include <random>
#include <future>
#include <thread>

#include "../botcommander.hpp"
#include "log.hpp"

namespace
{
bool containsAny(const std::vector<std::string> &list1, const std::vector<std::string> &list2)
{
    for (const auto &item : list1)
    {
        if (std::find(list2.begin(), list2.end(), item) != list2.end())
        {
            return true;
        }
    }
    return false;
}

int findMatchingIndex(const std::vector<std::string> &where, const std::string &what)
{
    for (size_t i = 0; i < where.size(); ++i)
    {
        if (where[i] == what)
        {
            return i;
        }
    }
    return -1;
}
} // namespace

namespace Bot
{
const BotCommander &BotCommander::commandQuizKanaReading(TgBot::Message::Ptr message)
{
    std::string correctAnswer = KanaProc::toRomaji(quizRandomKana_);
    std::string userAnswerRomaji = KanaProc::toRomaji(KanaProc::fromRomaji(message->text));
    LOG_DEBUG("User thinks that {} reads as {}\n", quizRandomKana_, message->text);
    LOG_DEBUG("{} ==> {}\n", correctAnswer, userAnswerRomaji);

    if (correctAnswer == userAnswerRomaji)
    {
        bot_.getApi().sendMessage(message->chat->id, "*Correct!*", nullptr, nullptr, nullptr, "Markdown");
    }
    else
    {
        bot_.getApi().sendMessage(message->chat->id, std::format("*Wrong!* It reads as *{}*", correctAnswer), nullptr,
                                  nullptr, nullptr, "Markdown");
    }
    bot_.getApi().sendMessage(message->chat->id, "Continue?", nullptr, nullptr, continueKeyboard_);
    commandStack_[message->chat->id] = BotCommand::quizKanaReading;
    return *this;
}

const BotCommander &BotCommander::commandQuizKanaReading(int64_t userID)
{
    LOG_DEBUG("User {} wants to train kana reading\n", userID);
    bot_.getApi().sendDice(userID, false, nullptr, nullptr, "🎲");
    Training::JlptTraining::Ptr training;
    try
    {
        training = std::make_unique<Training::JlptTraining>(5);
    }
    catch (const std::runtime_error &e)
    {
        bot_.getApi().sendMessage(userID, std::format("Error: {}", e.what()));
        LOG_DEBUG("Error: {}\n", e.what());
        return *this;
    }

    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> intDist(3, 8);
    std::uniform_real_distribution<float> floatDist(0.0, 1.0);
    int randomInt = intDist(gen);
    float randomFloat = floatDist(gen);
    quizRandomKana_ = training->getRandomKanaWord(randomInt, randomFloat);
    std::string question = std::format("Can you read it? *{}*. _Repeat it in romaji_", quizRandomKana_);
    bot_.getApi().sendMessage(userID, question, nullptr, nullptr, nullptr, "Markdown");
    LOG_DEBUG("Finished quiz kana reading\n");
    commandStack_[userID] = BotCommand::quizKanaReading;

    return *this;
}

const BotCommander &BotCommander::commandQuizWordReading(int64_t userID)
{
    LOG_DEBUG("User {} wants to train word reading\n", userID);
    Training::JlptTraining::Ptr training;
    try
    {
        training = std::make_unique<Training::JlptTraining>(5);
    }
    catch (const std::runtime_error &e)
    {
        bot_.getApi().sendMessage(userID, std::format("Error: {}", e.what()));
        LOG_DEBUG("Error: {}\n", e.what());
        return *this;
    }
    std::string exampleWord = training->getRandomWord();
    if (exampleWord.empty())
    {
        LOG_DEBUG("Couldn't get random word\n");
        return *this;
    }

    auto readings = training->prepareQuizReadingsForWord(exampleWord, 4);
    if (readings.empty())
    {
        LOG_DEBUG("Couldn't get readings for word {}\n", exampleWord);
        return *this;
    }

    auto wordReadings = training->getWordReadings(exampleWord);
    if (wordReadings.empty())
    {
        LOG_DEBUG("Couldn't get word readings for word {}\n", exampleWord);
        return *this;
    }

    int index = 1;
    for (const auto &r : wordReadings)
    {
        index = findMatchingIndex(readings, r);
        if (index != -1)
        {
            break;
        }
    }

    if (index == -1)
    {
        LOG_DEBUG("No matching index found\n");
        return *this;
    }

    LOG_DEBUG("Word: {}, Matching index: {} [{}]\n", exampleWord, index, readings[index]);
    bot_.getApi().sendMessage(userID, "_How does this read?_", nullptr, nullptr, nullptr, "Markdown");
    bot_.getApi().sendPoll(userID, exampleWord, readings, false, nullptr, nullptr, true, "quiz", false, index);
    commandStack_[userID] = BotCommand::quizReading;
    registerQuizCallback(userID, [this](TgBot::PollAnswer::Ptr answer) { handleQuizReply(answer); });
    LOG_DEBUG("Finished quiz word reading\n");
    return *this;
}

const BotCommander &BotCommander::commandQuizWordMeaning(int64_t userID)
{
    LOG_DEBUG("User {} wants to train word meaning\n", userID);
    Training::JlptTraining::Ptr training;
    try
    {
        training = std::make_unique<Training::JlptTraining>(5);
    }
    catch (const std::runtime_error &e)
    {
        bot_.getApi().sendMessage(userID, std::format("Error: {}", e.what()));
        LOG_DEBUG("Error: {}\n", e.what());
        return *this;
    }
    std::string exampleWord = training->getRandomWord();
    if (exampleWord.empty())
    {
        LOG_DEBUG("Couldn't get random word\n");
        return *this;
    }
    auto translations = training->prepareQuizTranslationsForWord(exampleWord, 4);
    if (translations.empty())
    {
        LOG_DEBUG("Couldn't get translations for word {}\n", exampleWord);
        return *this;
    }
    auto wordTranslations = training->getWordTranslations(exampleWord);
    if (wordTranslations.empty())
    {
        LOG_DEBUG("Couldn't get word translations for word {}\n", exampleWord);
        return *this;
    }
    int index = -1;
    for (const auto &t : wordTranslations)
    {
        index = findMatchingIndex(translations, t);
        if (index != -1)
        {
            break;
        }
    }

    LOG_DEBUG("Word: {}, Matching index: {} [{}]\n", exampleWord, index, translations[index]);
    bot_.getApi().sendMessage(userID, "What does this mean?", nullptr, nullptr, nullptr, "Markdown");
    bot_.getApi().sendPoll(userID, exampleWord, translations, false, nullptr, nullptr, true, "quiz", false, index);
    commandStack_[userID] = BotCommand::quizMeaning;
    LOG_DEBUG("Finished quiz word meaning\n");
    return *this;
}

void BotCommander::commandQuizRandomAsync(int64_t userID)
{
    auto future = std::async(std::launch::async, &BotCommander::commandQuizRandom, this, userID);
}

const BotCommander &BotCommander::commandQuizRandom(int64_t userID)
{
    LOG_DEBUG("User {} wants to train random quiz\n", userID);
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> dis(0, 2);
    int choice = dis(gen);
    LOG_DEBUG("Random choice: {}\n", choice);
    if (choice == 0)
    {
        std::thread([this, userID]() { this->commandQuizWordMeaning(userID); }).detach();
    }
    else if (choice == 1)
    {
        std::thread([this, userID]() { this->commandQuizKanaReading(userID); }).detach();
    }
    else if (choice == 2)
    {
        std::thread([this, userID]() { this->commandQuizWordReading(userID); }).detach();
    }
    return *this;
}
} // namespace Bot