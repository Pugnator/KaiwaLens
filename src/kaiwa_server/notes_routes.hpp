#include "crow.h"
#include "crow/middlewares/session.h"
#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include "json_utils.hpp"

#include <optional>
#include <string>
#include <vector>

namespace
{
    namespace JsonUtil = KaiwaServer::JsonUtil;

    std::optional<uint32_t> parseUint32Query(const crow::request &req, crow::response &res, const char *field)
    {
        if (const char *value = req.url_params.get(field))
        {
            try
            {
                return static_cast<uint32_t>(std::stoul(value));
            }
            catch (const std::exception &)
            {
                JsonUtil::sendBadRequest(res, std::string("Invalid value for '") + field + "'");
                return std::nullopt;
            }
        }
        JsonUtil::sendBadRequest(res, std::string("Missing query parameter '") + field + "'");
        return std::nullopt;
    }

    std::optional<int64_t> parseInt64Query(const crow::request &req, crow::response &res, const char *field)
    {
        if (const char *value = req.url_params.get(field))
        {
            try
            {
                return static_cast<int64_t>(std::stoll(value));
            }
            catch (const std::exception &)
            {
                JsonUtil::sendBadRequest(res, std::string("Invalid value for '") + field + "'");
                return std::nullopt;
            }
        }
        JsonUtil::sendBadRequest(res, std::string("Missing query parameter '") + field + "'");
        return std::nullopt;
    }
} // namespace

namespace NotesRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    CROW_ROUTE(app, "/notes/words/add").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                               {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto jmid = JsonUtil::readIntegralField<uint32_t>(json, res, "jmid");
            if (!jmid) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesAddWord(*jmid, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Word added successfully." : "Failed to add word."); });

    CROW_ROUTE(app, "/notes/words/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                    {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto jmid = JsonUtil::readIntegralField<uint32_t>(json, res, "jmid");
            if (!jmid) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesRmWord(*jmid, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Word removed successfully." : "Failed to remove word."); });

    CROW_ROUTE(app, "/notes/words/is-added").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            auto jmid = parseUint32Query(req, res, "jmid");
            if (!jmid) return;
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            bool isAdded = Notes::notesIsWordAdded(*jmid, *userId);
            crow::json::wvalue body;
            body["isAdded"] = isAdded;
            body["success"] = true;
            JsonUtil::sendJsonResponse(res, std::move(body), 200); });

    CROW_ROUTE(app, "/notes/words/list").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                               {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            auto list = Notes::notesGetUserWordNotesList(*userId);
            JsonUtil::sendListResponse(res, "wordList", list); });

    CROW_ROUTE(app, "/notes/words/export").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesExportWordList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Word list exported successfully." : "Failed to export word list."); });

    CROW_ROUTE(app, "/notes/words/import").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesImportWordList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Word list imported successfully." : "Failed to import word list."); });

    CROW_ROUTE(app, "/notes/words/clear").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            Notes::notesWordNotesListClear(*userId);
            JsonUtil::sendOperationResult(res, true, "Word notes list cleared."); });

    // Kanji
    CROW_ROUTE(app, "/notes/kanji/add").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                               {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto kanjiId = JsonUtil::readIntegralField<uint32_t>(json, res, "kanjiId");
            if (!kanjiId) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesAddKanji(*kanjiId, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Kanji added successfully." : "Failed to add kanji."); });

    CROW_ROUTE(app, "/notes/kanji/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                    {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto kanjiId = JsonUtil::readIntegralField<uint32_t>(json, res, "kanjiId");
            if (!kanjiId) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesRmKanji(*kanjiId, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Kanji removed successfully." : "Failed to remove kanji."); });

    CROW_ROUTE(app, "/notes/kanji/is-added").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            auto kanjiId = parseUint32Query(req, res, "kanjiId");
            if (!kanjiId) return;
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            bool isAdded = Notes::notesIsKanjiAdded(*kanjiId, *userId);
            crow::json::wvalue body;
            body["isAdded"] = isAdded;
            body["success"] = true;
            JsonUtil::sendJsonResponse(res, std::move(body), 200); });

    CROW_ROUTE(app, "/notes/kanji/list").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            auto list = Notes::notesGetUserKanjiNotesList(*userId);
            JsonUtil::sendListResponse(res, "kanjiList", list); });

    CROW_ROUTE(app, "/notes/kanji/export").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesExportKanjiList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Kanji list exported successfully." : "Failed to export kanji list."); });

    CROW_ROUTE(app, "/notes/kanji/import").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                  {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesImportKanjiList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Kanji list imported successfully." : "Failed to import kanji list."); });

    CROW_ROUTE(app, "/notes/kanji/clear").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            Notes::notesKanjiNotesListClear(*userId);
            JsonUtil::sendOperationResult(res, true, "Kanji notes list cleared."); });

    // Sentences
    CROW_ROUTE(app, "/notes/sentences/add").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                    {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto tatoebaId = JsonUtil::readIntegralField<uint32_t>(json, res, "tatoebaId");
            if (!tatoebaId) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesAddSentence(*tatoebaId, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Sentence added successfully." : "Failed to add sentence."); });

    CROW_ROUTE(app, "/notes/sentences/remove").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                        {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto tatoebaId = JsonUtil::readIntegralField<uint32_t>(json, res, "tatoebaId");
            if (!tatoebaId) return;
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            bool success = Notes::notesRmSentence(*tatoebaId, *userId);
            JsonUtil::sendOperationResult(res, success, success ? "Sentence removed successfully." : "Failed to remove sentence."); });

    CROW_ROUTE(app, "/notes/sentences/is-added").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                       {
            auto tatoebaId = parseUint32Query(req, res, "tatoebaId");
            if (!tatoebaId) return;
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            bool isAdded = Notes::notesIsSentenceAdded(*tatoebaId, *userId);
            crow::json::wvalue body;
            body["isAdded"] = isAdded;
            body["success"] = true;
            JsonUtil::sendJsonResponse(res, std::move(body), 200); });

    CROW_ROUTE(app, "/notes/sentences/list").methods("GET"_method)([](const crow::request &req, crow::response &res)
                                                                   {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            auto list = Notes::notesGetUserSentenceNotesList(*userId);
            JsonUtil::sendListResponse(res, "sentenceList", list); });

    CROW_ROUTE(app, "/notes/sentences/export").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                     {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesExportSentenceList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Sentence list exported successfully." : "Failed to export sentence list."); });

    CROW_ROUTE(app, "/notes/sentences/import").methods("POST"_method)([](const crow::request &req, crow::response &res)
                                                                     {
            auto json = crow::json::load(req.body);
            if (!json) {
                JsonUtil::sendBadRequest(res, "Invalid JSON body");
                return;
            }
            auto userId = JsonUtil::readIntegralField<int64_t>(json, res, "userId");
            if (!userId) return;
            auto filename = JsonUtil::readStringField(json, res, "filename");
            if (!filename) return;
            bool success = Notes::notesImportSentenceList(*userId, *filename);
            JsonUtil::sendOperationResult(res, success, success ? "Sentence list imported successfully." : "Failed to import sentence list."); });

    CROW_ROUTE(app, "/notes/sentences/clear").methods("DELETE"_method)([](const crow::request &req, crow::response &res)
                                                                      {
            auto userId = parseInt64Query(req, res, "userId");
            if (!userId) return;
            Notes::notesSentenceNotesListClear(*userId);
            JsonUtil::sendOperationResult(res, true, "Sentence notes list cleared."); });
  }
}