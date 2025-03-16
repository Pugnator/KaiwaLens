#include "crow.h"
#include "crow/middlewares/session.h"
#include "logger/log.hpp"
#include <thread>
#include "kaiwalens.hpp"

namespace DictManagementRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    CROW_ROUTE(app, "/dict-management/databases/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                {
        LOG_DEBUG("Updating databases.\n");
        bool result = DictManagement::updateDatabases();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Update successful" : "Update failed";
        res.code = result ? 200 : 500;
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

    CROW_ROUTE(app, "/dict-management/kanji/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                            {
        LOG_DEBUG("Updating kanji.\n");
        std::jthread([] {
        DictManagement::updateKanji();
        }).detach();

        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "Kanji update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji-vg/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                               {
        LOG_DEBUG("Updating kanji VG.\n");
        std::jthread([] {
        DictManagement::updateKanjiVG();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "Kanji VG update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jmdict/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                             {
        LOG_DEBUG("Updating JMdict.\n");
        std::jthread([] {
        DictManagement::updateJmDict();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "JMdict update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                              {
        LOG_DEBUG("Updating Tatoeba.\n");
        std::jthread([] {
        DictManagement::updateTatoebaDict();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "Tatoeba update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba-audio/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                    {
        LOG_DEBUG("Updating Tatoeba audio.\n");
        std::jthread([] {
        DictManagement::updateTatoebaAudio();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "Tatoeba audio update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jlpt-dict/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                {
        LOG_DEBUG("Updating JLPT dict.\n");
        std::jthread([] {
        DictManagement::updateJLPTdict();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "JLPT dict update started";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/wordnet-synonyms/update").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                                       {
        LOG_DEBUG("Updating WordNet synonyms.\n");
        std::jthread([] {
        DictManagement::updateWordNetSynonyms();
        }).detach();
        crow::json::wvalue response_body;
        response_body["success"] = true;
        response_body["message"] = "WordNet synonyms update sarted";
        res.code = 202;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji-vg/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                             {
        LOG_DEBUG("Checking if Kanji VG is empty.\n");
        bool result = DictManagement::isKanjiVGEmpty();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Kanji VG is empty" : "Kanji VG is not empty";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/kanji/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                          {
        LOG_DEBUG("Checking if Kanji is empty.\n");
        bool result = DictManagement::isKanjiEmpty();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Kanji is empty" : "Kanji is not empty";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jmdict/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                           {
        LOG_DEBUG("Checking if JMdict is empty.\n");
        bool result = DictManagement::isJmDictEmpty();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "JMdict is empty" : "JMdict is not empty";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/tatoeba/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                            {
        LOG_DEBUG("Checking if Tatoeba is empty.\n");
        bool result = DictManagement::isTatoebaDictEmpty();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "Tatoeba is empty" : "Tatoeba is not empty";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });

    CROW_ROUTE(app, "/dict-management/jlpt-dict/empty").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                              {
        LOG_DEBUG("Checking if JLPT dict is empty.\n");
        bool result = DictManagement::isJLPTdictEmpty();
        crow::json::wvalue response_body;
        response_body["success"] = result;
        response_body["message"] = result ? "JLPT dict is empty" : "JLPT dict is not empty";
        res.code = result ? 200 : 500;
        res.write(response_body.dump());
        res.end(); });
  }
} // namespace DictManagementRoutes