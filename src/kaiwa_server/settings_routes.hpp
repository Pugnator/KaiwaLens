#include "crow.h"
#include "crow/middlewares/session.h"
#include "logger/log.hpp"
#include "kaiwalens.hpp"

namespace SettingsRoutes
{
  using Session = crow::SessionMiddleware<crow::InMemoryStore>;
  void initRoutes(crow::App<crow::CookieParser, Session> &app)
  {
    // Get all dictionary names
    CROW_ROUTE(app, "/dictionary/names").methods("GET"_method)([]()
                                                               {
        std::vector<std::string> names = Settings::getDictionaryNames();
        crow::json::wvalue response;
        response["dictionaryNames"] = names;
        return response; });

    // Get URLs for a specific dictionary
    CROW_ROUTE(app, "/dictionary/<string>/urls").methods("GET"_method)([](const std::string &dictionaryName)
                                                                       {
        std::vector<std::string> urls = Settings::getDictionaryUrls(dictionaryName);
        crow::json::wvalue response;
        response["urls"] = urls;
        return response; });

    // Check if a dictionary is enabled
    CROW_ROUTE(app, "/dictionary/<string>/enabled").methods("GET"_method)([](const std::string &dictionaryName)
                                                                          {
        bool enabled = Settings::isDictionaryEnabled(dictionaryName);
        crow::json::wvalue response;
        response["enabled"] = enabled;
        return response; });

    // Enable or disable a dictionary
    CROW_ROUTE(app, "/dictionary/<string>/enabled").methods("POST"_method)([](const crow::request &req, const std::string &dictionaryName)
                                                                           {
        auto body = crow::json::load(req.body);
        if (!body || !body.has("enabled")) {
            return crow::response(400, "Invalid JSON: 'enabled' field is missing.");
        }
        bool enabled = body["enabled"].b();
        Settings::setDictionaryEnabled(dictionaryName, enabled);
        return crow::response(204); });

    // Get the last update time for a dictionary
    CROW_ROUTE(app, "/dictionary/<string>/last-update").methods("GET"_method)([](const std::string &dictionaryName)
                                                                              {
        time_t lastUpdate = Settings::getDictionaryLastUpdate(dictionaryName);
        crow::json::wvalue response;
        response["lastUpdate"] = static_cast<int64_t>(lastUpdate);
        return response; });

    // Set the last update time for a dictionary
    CROW_ROUTE(app, "/dictionary/<string>/last-update").methods("POST"_method)([](const crow::request &req, const std::string &dictionaryName)
                                                                               {
        auto body = crow::json::load(req.body);
        if (!body || !body.has("updateTime")) {
            return crow::response(400, "Invalid JSON: 'updateTime' field is missing.");
        }
        time_t updateTime = body["updateTime"].i();
        bool success = Settings::setDictionaryLastUpdate(dictionaryName, updateTime);
        if (!success) {
            return crow::response(500, "Failed to update dictionary last update time.");
        }
        return crow::response(204); });

    // Get the current romanization mode
    CROW_ROUTE(app, "/dictionary/romanization-mode").methods("GET"_method)([]()
                                                                           {
        std::string mode = Settings::getRomanizationMode();
        crow::json::wvalue response;
        response["romanizationMode"] = mode;
        return response; });

    // Get the main database path
    CROW_ROUTE(app, "/dictionary/main-database-path").methods("GET"_method)([]()
                                                                            {
        std::string dbPath = Settings::getMainDatabasePath();
        crow::json::wvalue response;
        response["mainDatabasePath"] = dbPath;
        return response; });
  }
}