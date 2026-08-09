#include <csignal>

#include <tgbot/tgbot.h>
#include <log.hpp>

#include "botcommander.hpp"
#include <metrics/profiler.hpp>

std::atomic<bool> sigintReceived(false);

void llm_smoke_test();

void handleSignal(int s)
{
    LOG_INFO("Got SIGINT, exiting\n");
    sigintReceived = true;
    Profiler::getInstance().dumpTextReport("metrics.txt");
}

int main()
{
    constexpr RotationConfig logRotation{.max_file_size = 5 * 1024 * 1024, .max_backup_count = 5, .compress = true};
    Log::get().configure(TraceType::file, "log.txt", logRotation).set_level(TraceSeverity::debug);
    int n_predict = 32;

    // llm_smoke_test();
    // return 0;

    int lastUpdateId = 0;
    try
    {
        TgBot::Bot bot("REVOKED-TELEGRAM-TOKEN");
        Bot::BotCommander::Ptr commander = std::make_unique<Bot::BotCommander>(bot);
        std::vector<TgBot::BotCommand::Ptr> commands;
        TgBot::BotCommand::Ptr cmdArray = std::make_shared<TgBot::BotCommand>();
        cmdArray->command = "search";
        cmdArray->description = "Поиск слова в словаре.";
        commands.push_back(cmdArray);
        cmdArray = std::make_shared<TgBot::BotCommand>();
        cmdArray->command = "example";
        cmdArray->description = "Поиск примера использования в словаре.";
        commands.push_back(cmdArray);
        cmdArray = std::make_shared<TgBot::BotCommand>();
        cmdArray->command = "quiz";
        cmdArray->description = "Начать викторину. Вы можете выбрать между различными типами вопросов.";
        commands.push_back(cmdArray);
        cmdArray = std::make_shared<TgBot::BotCommand>();
        cmdArray->command = "info";
        cmdArray->description = "Объясняет слово, кандзи или пример в словаре.";
        commands.push_back(cmdArray);
        bot.getApi().setMyCommands(commands);

        bot.getEvents().onUnknownCommand([&commander](TgBot::Message::Ptr message)
                                         { commander->parseCommand(message); });

        bot.getEvents().onNonCommandMessage([&commander](TgBot::Message::Ptr message)
                                            { commander->parseUserInputAsync(message); });

        bot.getEvents().onCallbackQuery([&commander](TgBot::CallbackQuery::Ptr query)
                                        { commander->parseCallback(query); });

        bot.getEvents().onInlineQuery([&commander](TgBot::InlineQuery::Ptr query)
                                      { commander->parseInlineQuery(query); });

        bot.getEvents().onChosenInlineResult([&commander](TgBot::ChosenInlineResult::Ptr result)
                                             { commander->parseChosenInlineResult(result); });

        bot.getEvents().onEditedMessage([&commander](TgBot::Message::Ptr message)
                                        { commander->parseEditedMessage(message); });

        signal(SIGINT, handleSignal);
        bot.getApi().deleteWebhook();
        TgBot::TgLongPoll longPoll(bot);

        LOG_INFO("Bot {} started\n", bot.getApi().getMe()->username);
        while (!sigintReceived)
        {
            longPoll.start();
        }
    }
    catch (TgBot::TgException &e)
    {
        LOG_EXCEPTION("Runtime error", e);
    }
}
