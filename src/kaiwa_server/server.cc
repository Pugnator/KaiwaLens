#include "crow.h"
#include <jwt-cpp/jwt.h>
#include "crow/middlewares/session.h"
#include "dict_management_routes.hpp"
#include "notes_routes.hpp"
#include "settings_routes.hpp"
#include "search_routes.hpp"
#include "utilities_routes.hpp"

using Session = crow::SessionMiddleware<crow::InMemoryStore>;

int main()
{
  crow::App<crow::CookieParser, Session> app{Session{
      crow::CookieParser::Cookie("session").max_age(24 * 60 * 60).path("/"),
      4,
      crow::InMemoryStore{}}};

  DictManagementRoutes::initRoutes(app);
  NotesRoutes::initRoutes(app);
  SettingsRoutes::initRoutes(app);
  SearchRoutes::initRoutes(app);
  UtilityRoutes::initRoutes(app);

  auto token = jwt::create()
                   .set_type("JWS")
                   .set_issuer("auth0")
                   .set_payload_claim("iss", jwt::claim(std::string("owner")))
                   .sign(jwt::algorithm::hs256{"secret"});

  app.port(18080).multithreaded().run();
}