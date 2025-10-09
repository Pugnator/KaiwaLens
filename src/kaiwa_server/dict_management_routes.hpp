#include "crow.h"
#include "crow/middlewares/session.h"
#include "logger/log.hpp"
#include <algorithm>
#include <atomic>
#include <cctype>
#include <mutex>
#include <string>
#include <thread>
#include "kaiwalens.hpp"

namespace
{
    struct DatabasesUpdateState
    {
        std::atomic<bool> running{false};
        std::atomic<int> progress{-1};
        std::atomic<bool> hadResult{false};
        std::atomic<bool> lastSuccess{false};
        mutable std::mutex messageMutex;
        std::string lastMessage;

        void reset()
        {
            running.store(false);
            progress.store(-1);
            hadResult.store(false);
            lastSuccess.store(false);
            std::scoped_lock lock(messageMutex);
            lastMessage.clear();
        }

        void setMessage(const char *msg)
        {
            std::scoped_lock lock(messageMutex);
            lastMessage = msg ? msg : "";
        }

        std::string getMessage() const
        {
            std::scoped_lock lock(messageMutex);
            return lastMessage;
        }
    };

    DatabasesUpdateState g_updateState;

    bool parseForceFlag(const crow::request &req)
    {
        if (const char *value = req.url_params.get("force"))
        {
            std::string flagValue(value);
            std::transform(flagValue.begin(), flagValue.end(), flagValue.begin(), [](unsigned char c)
                       { return static_cast<char>(std::tolower(c)); });
            return flagValue == "1" || flagValue == "true" || flagValue == "yes";
        }
        return false;
    }
} // namespace

namespace DictManagementRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
        CROW_ROUTE(app, "/dict-management/databases/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                                                                                                                 {
                if (g_updateState.running.load())
                {
                    crow::json::wvalue response_body;
                    response_body["message"] = "Update already in progress";
                    response_body["running"] = true;
                    res.code = 409;
                    res.write(response_body.dump());
                    res.end();
                    return;
                }

                LOG_DEBUG("Starting databases update.\n");
                g_updateState.reset();
                g_updateState.running.store(true);
                g_updateState.progress.store(0);

                std::jthread([]
                                         {
                    bool result = DictManagement::updateDatabases([](int progress, const char *message) {
                        g_updateState.progress.store(progress);
                        g_updateState.setMessage(message);
                    });
                    g_updateState.running.store(false);
                    g_updateState.progress.store(100);
                    g_updateState.hadResult.store(true);
                    g_updateState.lastSuccess.store(result);
                    g_updateState.setMessage(result ? "Update completed" : "Update failed"); });

                crow::json::wvalue response_body;
                response_body["message"] = "Update started";
                res.code = 202;
                res.write(response_body.dump());
                res.end(); });

        CROW_ROUTE(app, "/dict-management/databases/update/status").methods("GET"_method)([](const crow::request &, crow::response &res)
                                                                                                                                                                                {
                crow::json::wvalue response_body;
                response_body["running"] = g_updateState.running.load();
                response_body["progress"] = g_updateState.progress.load();
                response_body["message"] = g_updateState.getMessage();
                response_body["completed"] = g_updateState.hadResult.load();
                if (g_updateState.hadResult.load())
                {
                    response_body["success"] = g_updateState.lastSuccess.load();
                }
                res.code = 200;
                res.write(response_body.dump());
                res.end(); });

        CROW_ROUTE(app, "/dict-management/databases/cancel").methods("POST"_method)([](const crow::request &, crow::response &res)
                                                                                      {
            LOG_DEBUG("Cancelling database update.\n");
            DictManagement::cancelUpdate();
            crow::json::wvalue response_body;
            response_body["success"] = true;
            response_body["message"] = "Cancellation requested";
            res.code = 202;
            res.write(response_body.dump());
            res.end(); });

        CROW_ROUTE(app, "/dict-management/databases/is-cancelled").methods("GET"_method)([](const crow::request &, crow::response &res)
                                                                                                                                                                             {
                bool cancelled = DictManagement::isUpdateCancelled();
                crow::json::wvalue response_body;
                response_body["cancelled"] = cancelled;
                res.code = 200;
                res.write(response_body.dump());
                res.end(); });

    CROW_ROUTE(app, "/dict-management/databases/reindex").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                 {
        LOG_DEBUG("Reindexing databases.\n");
        bool result = DictManagement::reindexDatabases();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Reindex successful" : "Reindex failed";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/dictionaries/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                                     {
        LOG_DEBUG("Removing dictionaries.\n");
        bool result = DictManagement::removeDictionaries();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Dictionaries removed" : "Dictionaries not removed";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                            {
        LOG_DEBUG("Updating kanji.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateKanji(force);
        }).detach();

        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "Kanji update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji-vg/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                               {
        LOG_DEBUG("Updating kanji VG.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateKanjiVG(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "Kanji VG update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jmdict/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                             {
        LOG_DEBUG("Updating JMdict.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateJmDict(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "JMdict update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                              {
        LOG_DEBUG("Updating Tatoeba.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateTatoebaDict(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "Tatoeba update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba-audio/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                                    {
        LOG_DEBUG("Updating Tatoeba audio.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateTatoebaAudio(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "Tatoeba audio update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jlpt-dict/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                                {
        LOG_DEBUG("Updating JLPT dict.\n");
        std::jthread([] {
        DictManagement::updateJLPTdict();
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = false;
        response_body["success"] = true;
        response_body["message"] = "JLPT dict update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/wordnet-synonyms/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                                       {
        LOG_DEBUG("Updating WordNet synonyms.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateWordNetSynonyms(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "WordNet synonyms update sarted";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/unidic/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                               {
        LOG_DEBUG("Updating UniDic.\n");
        bool force = parseForceFlag(req);
        std::jthread([force] {
        DictManagement::updateUniDic(force);
        }).detach();
        crow::json::wvalue response_body;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "UniDic update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/dictionary/update").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                                   {
        auto body = crow::json::load(req.body);
        if (!body || !body.has("name"))
        {
          res.code = 400;
          res.write("Missing 'name' field");
          res.end();
          return;
        }
        std::string dictName = body["name"].s();
        bool force = body.has("force") ? body["force"].b() : false;

    LOG_DEBUG("Updating single dictionary.\n");
        std::jthread([dictName, force]
                     {
          DictManagement::updateOneDictionary(dictName, force);
        }).detach();

        crow::json::wvalue response_body;
        response_body["name"] = dictName;
        response_body["force"] = force;
        response_body["success"] = true;
        response_body["message"] = "Dictionary update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji-vg/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                             {
        LOG_DEBUG("Checking if Kanji VG is empty.\n");
    bool result = DictManagement::isKanjiVGEmpty();
    crow::json::wvalue response_body;
    response_body["isEmpty"] = result;
    res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                          {
        LOG_DEBUG("Checking if Kanji is empty.\n");
    bool result = DictManagement::isKanjiEmpty();
    crow::json::wvalue response_body;
    response_body["isEmpty"] = result;
    res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jmdict/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                           {
        LOG_DEBUG("Checking if JMdict is empty.\n");
        bool result = DictManagement::isJmDictEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                            {
        LOG_DEBUG("Checking if Tatoeba is empty.\n");
        bool result = DictManagement::isTatoebaDictEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jlpt-dict/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                              {
        LOG_DEBUG("Checking if JLPT dict is empty.\n");
        bool result = DictManagement::isJLPTdictEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba-audio/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                   {
        LOG_DEBUG("Checking if Tatoeba audio is empty.\n");
        bool result = DictManagement::isTatoebaAudioEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/unidic/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                             {
        LOG_DEBUG("Checking if UniDic is empty.\n");
        bool result = DictManagement::isUniDicEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/wordnet-synonyms/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                      {
        LOG_DEBUG("Checking if WordNet synonyms are empty.\n");
        bool result = DictManagement::isWordNetSynonymsEmpty();
        crow::json::wvalue response_body;
        response_body["isEmpty"] = result;
        res.code = 200;
        res.write(response_body.dump());
        res.end(); });
  }
} // namespace DictManagementRoutes