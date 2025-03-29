#include "crow.h"
#include "crow/middlewares/session.h"
#include "logger/log.hpp"
#include "kaiwalens.hpp"

/*
Words	POST	/notes/words/add	Add a word to the user's notes.
Words	DELETE	/notes/words/remove	Remove a word from the user's notes.
Words	GET	/notes/words/is-added	Check if a word is in user's notes.
Words	GET	/notes/words/list	Get the user's word notes list.
Words	POST	/notes/words/export	Export user's word notes.
Words	POST	/notes/words/import	Import words into user's notes.
Words	DELETE	/notes/words/clear	Clear all word notes for the user.
Kanji	Similar endpoints as Words...
Sentences	Similar endpoints as Words...

*/

namespace NotesRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    CROW_ROUTE(app, "/notes/words/add").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                               {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            uint32_t jmid = json["jmid"].i();
            int64_t userId = json["userId"].i();
            bool success = Notes::notesAddWord(jmid, userId);
            res.code = success ? 200 : 500;
            res.end(success ? "Word added successfully." : "Failed to add word."); });

    CROW_ROUTE(app, "/notes/words/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                    {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            uint32_t jmid = json["jmid"].i();
            int64_t userId = json["userId"].i();
            bool success = Notes::notesRmWord(jmid, userId);
            res.code = success ? 200 : 500;
            res.end(success ? "Word removed successfully." : "Failed to remove word."); });

    CROW_ROUTE(app, "/notes/words/is-added").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            uint32_t jmid = std::stoi(req.url_params.get("jmid"));
            int64_t userId = std::stoll(req.url_params.get("userId"));
            bool isAdded = Notes::notesIsWordAdded(jmid, userId);
            res.code = 200;
            res.end(isAdded ? "true" : "false"); });

    CROW_ROUTE(app, "/notes/words/list").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                               {
            int64_t userId = std::stoll(req.url_params.get("userId"));
            auto list = Notes::notesGetUserWordNotesList(userId);
            crow::json::wvalue response;
            response["wordList"] = list;
            res.code = 200;
            res.write(response.dump());
            res.end(); });

    CROW_ROUTE(app, "/notes/words/export").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            int64_t userId = json["userId"].i();
            std::string filename = json["filename"].s();
            bool success = Notes::notesExportWordList(userId, filename);
            res.code = success ? 200 : 500;
            res.end(success ? "Word list exported successfully." : "Failed to export word list."); });

    CROW_ROUTE(app, "/notes/words/import").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            int64_t userId = json["userId"].i();
            std::string filename = json["filename"].s();
            bool success = Notes::notesImportWordList(userId, filename);
            res.code = success ? 200 : 500;
            res.end(success ? "Word list imported successfully." : "Failed to import word list."); });

    CROW_ROUTE(app, "/notes/words/clear").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            int64_t userId = std::stoll(req.url_params.get("userId"));
            Notes::notesWordNotesListClear(userId);
            res.code = 200;
            res.end("Word notes list cleared."); });

    // Kanji
    CROW_ROUTE(app, "/notes/kanji/add").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                               {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            uint32_t kanjiId = json["kanjiId"].i();
            int64_t userId = json["userId"].i();
            bool success = Notes::notesAddKanji(kanjiId, userId);
            res.code = success ? 200 : 500;
            res.end(success ? "Kanji added successfully." : "Failed to add kanji."); });

    CROW_ROUTE(app, "/notes/kanji/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                    {
            auto json = crow::json::load(req.body);
            if (!json) {
                res.code = 400;
                res.end("Invalid JSON");
                return;
            }
            uint32_t kanjiId = json["kanjiId"].i();
            int64_t userId = json["userId"].i();
            bool success = Notes::notesRmKanji(kanjiId, userId);
            res.code = success ? 200 : 500;
            res.end(success ? "Kanji removed successfully." : "Failed to remove kanji."); });
  }
}