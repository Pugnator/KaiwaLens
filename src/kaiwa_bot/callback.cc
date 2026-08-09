#include "botcommander.hpp"
#include "log.hpp"

namespace Bot
{
void BotCommander::parseCallback(const TgBot::CallbackQuery::Ptr &query)
{
    int64_t userID = query->from->id;
    if (query->from->isBot)
    {
        LOG_DEBUG("Skipping bot message\n");
        return;
    }

    int64_t chatID = query->message->chat->id;
    if (chatID < 0)
    {
        bot_.getApi().sendMessage(chatID, "Groups are not supported yet.");
        return;
    }
    LOG_DEBUG("User {} callback {}\n", userID, query->data);

    if (StringTools::startsWith(query->data, "Kana reading"))
    {
        commandQuizKanaReading(userID);
    }
    else if (StringTools::startsWith(query->data, "Word reading"))
    {
        commandQuizWordReading(userID);
    }
    else if (StringTools::startsWith(query->data, "Word meaning"))
    {
        commandQuizWordMeaning(userID);
    }
    else if (StringTools::startsWith(query->data, "Random test"))
    {
        commandQuizRandomAsync(userID);
    }
    else if (StringTools::startsWith(query->data, "Stop"))
    {
        if (userReplyStack_.find(userID) != userReplyStack_.end() && userReplyStack_[userID] == UserReply::waiting)
        {
            LOG_DEBUG("User {} wants to stop\n", userID);
            userReplyStack_[userID] = UserReply::stop;
        }
        commandStack_.erase(userID);
        bot_.getApi().sendMessage(userID, "Done.");
        return;
    }
    else if (StringTools::startsWith(query->data, "One more"))
    {
        LOG_DEBUG("User {} wants to continue\n", userID);
        if (userReplyStack_.find(userID) != userReplyStack_.end() && userReplyStack_[userID] == UserReply::waiting)
        {
            LOG_DEBUG("User {} reply stack is waiting\n", userID);
            userReplyStack_[userID] = UserReply::goon;
            return;
        }

        LOG_DEBUG("User {} reply stack is not waiting\n", userID);
        if (commandStack_[userID] == BotCommand::quizKanaReading)
        {
            LOG_DEBUG("User {} wants to continue quizKanaReading\n", userID);
            commandQuizKanaReading(userID);
        }
        else if (commandStack_[userID] == BotCommand::quizMeaning)
        {
            LOG_DEBUG("User {} wants to continue quizMeaning\n", userID);
            commandQuizWordMeaning(userID);
        }
        else if (commandStack_[userID] == BotCommand::quizReading)
        {
            LOG_DEBUG("User {} wants to continue quizReading\n", userID);
            commandQuizWordReading(userID);
        }
        else
        {
            LOG_DEBUG("User {} wants to continue unknown command\n", userID);
            bot_.getApi().sendMessage(userID, "Nothing to continue. Select new command.", nullptr, nullptr, nullptr,
                                      "Markdown");
        }
    }
    else
    {
        LOG_DEBUG("Unknown callback {}\n", query->data);
    }
}

void BotCommander::handleQuizReply(TgBot::PollAnswer::Ptr answer)
{
    LOG_DEBUG("Received reply from user {} for quiz: {}\n", answer->user->id, answer->optionIds[0]);
}
} // namespace Bot