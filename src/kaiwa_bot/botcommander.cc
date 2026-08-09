#include "botcommander.hpp"
#include "log.hpp"

namespace Bot
{
BotCommander::BotCommander(TgBot::Bot &bot) : bot_(bot)
{
    userManager_ = std::make_unique<Bot::UserManager>(bot_);

    quizKeyboard_ = std::make_shared<TgBot::InlineKeyboardMarkup>();
    createInlineKeyboard({{"Kana reading", "Word reading", "Word meaning"}, {"Random test"}}, quizKeyboard_);

    continueKeyboard_ = std::make_shared<TgBot::InlineKeyboardMarkup>();
    createInlineKeyboard({{"One more"}, {"Stop"}}, continueKeyboard_);

    difficultyLevelKeyboard_ = std::make_shared<TgBot::InlineKeyboardMarkup>();
    createInlineKeyboard({{"I'm Too Young to Die"}, {"Hurt Me Plenty"}, {"Ultra Violence"}, {"Unthinkable"}},
                         difficultyLevelKeyboard_);

    search_ = std::make_shared<Search::DictSearch>();

    bot_.getEvents().onPollAnswer(
        [this](TgBot::PollAnswer::Ptr answer)
        {
            processQuizReplies(answer);
            LOG_DEBUG("Poll answer received: {}\n", answer->user->id);
            this->userReplyStack_.erase(answer->user->id);
            this->bot_.getApi().sendMessage(answer->user->id, "Continue?", nullptr, nullptr, continueKeyboard_);
        });
}

const BotCommander &BotCommander::wordOfDay(int64_t userId)
{
    return *this;
}

void BotCommander::createOneColumnKeyboard(const std::vector<std::string> &buttonStrings,
                                           TgBot::ReplyKeyboardMarkup::Ptr &kb)
{
    for (size_t i = 0; i < buttonStrings.size(); ++i)
    {
        std::vector<TgBot::KeyboardButton::Ptr> row;
        TgBot::KeyboardButton::Ptr button = std::make_shared<TgBot::KeyboardButton>();
        button->text = buttonStrings[i];
        row.push_back(button);
        kb->keyboard.push_back(row);
    }
}

void BotCommander::createKeyboard(const std::vector<std::vector<std::string>> &buttonLayout,
                                  TgBot::ReplyKeyboardMarkup::Ptr &kb)
{
    try
    {
        for (size_t i = 0; i < buttonLayout.size(); ++i)
        {
            std::vector<TgBot::KeyboardButton::Ptr> row;
            for (size_t j = 0; j < buttonLayout[i].size(); ++j)
            {
                TgBot::KeyboardButton::Ptr button = std::make_shared<TgBot::KeyboardButton>();
                button->text = buttonLayout[i][j];
                row.push_back(button);
            }
            kb->keyboard.push_back(row);
        }
    }
    catch (const TgBot::TgException &e)
    {
        LOG_EXCEPTION("Exception while creating a reply keyboard", e);
    }
}

void BotCommander::createInlineKeyboard(const std::vector<std::vector<std::string>> &buttonLayout,
                                        TgBot::InlineKeyboardMarkup::Ptr &kb)
{
    try
    {
        for (size_t i = 0; i < buttonLayout.size(); ++i)
        {
            std::vector<TgBot::InlineKeyboardButton::Ptr> row;
            for (size_t j = 0; j < buttonLayout[i].size(); ++j)
            {
                TgBot::InlineKeyboardButton::Ptr button = std::make_shared<TgBot::InlineKeyboardButton>();
                button->text = buttonLayout[i][j];
                button->callbackData = buttonLayout[i][j];
                row.push_back(button);
            }
            kb->inlineKeyboard.push_back(row);
        }
    }
    catch (const TgBot::TgException &e)
    {
        LOG_EXCEPTION("Exception while creating an inline keyboard", e);
    }
}

UserReply BotCommander::waitForUserReply(int64_t userID)
{
    bot_.getApi().sendMessage(userID, "Show more?", nullptr, nullptr, continueKeyboard_);
    userReplyStack_[userID] = UserReply::waiting;
    const auto start_time = std::chrono::steady_clock::now();
    const auto timeout_duration = std::chrono::milliseconds(10000);

    while (userReplyStack_[userID] != UserReply::goon && userReplyStack_[userID] != UserReply::stop)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (std::chrono::steady_clock::now() - start_time > timeout_duration)
        {
            LOG_DEBUG("Timeout while waiting for user reply\n");
            userReplyStack_.erase(userID);
            bot_.getApi().sendMessage(userID, "Timeout. Stopping.", nullptr, nullptr, nullptr, "Markdown");
            return UserReply::stop;
        }
    }

    auto it = userReplyStack_.find(userID);
    if (it == userReplyStack_.end())
    {
        LOG_DEBUG("User ID not found in userReplyStack\n");
        return UserReply::stop;
    }

    UserReply reply = it->second;
    userReplyStack_.erase(it);
    return reply;
}

void BotCommander::registerQuizCallback(int64_t userID, ReplyCallback callback)
{
    std::lock_guard<std::mutex> lock(replyCallbacksMutex);
    LOG_DEBUG("Registering reply callback for user {}\n", userID);
    replyCallbacks_[userID] = callback;
}

void BotCommander::unregisterQuizCallback(int64_t userID)
{
    std::lock_guard<std::mutex> lock(replyCallbacksMutex);
    LOG_DEBUG("Unregistering reply callback for user {}\n", userID);
    replyCallbacks_.erase(userID);
}

void BotCommander::processQuizReplies(TgBot::PollAnswer::Ptr answer)
{
    auto it = replyCallbacks_.find(answer->user->id);
    if (it != replyCallbacks_.end())
    {
        it->second(answer);
        unregisterQuizCallback(answer->user->id);
    }
}

std::string BotCommander::getStringToken(const std::string &input, unsigned index)
{
    std::istringstream iss(input);
    std::string token;

    for (unsigned i = 1; i <= index; ++i)
    {
        iss >> token;
        if (!iss)
        {
            return std::string();
        }
    }

    return token;
}
} // namespace Bot