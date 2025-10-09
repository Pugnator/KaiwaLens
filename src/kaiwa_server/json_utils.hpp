#pragma once

#include "crow.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace KaiwaServer::JsonUtil
{
inline void sendJsonResponse(crow::response &res, crow::json::wvalue body, int status)
{
    res.code = status;
    res.write(body.dump());
    res.end();
}

inline void sendBadRequest(crow::response &res, const std::string &message)
{
    crow::json::wvalue body;
    body["error"] = message;
    sendJsonResponse(res, std::move(body), 400);
}

inline void sendOperationResult(crow::response &res, bool success, const std::string &message)
{
    crow::json::wvalue body;
    body["success"] = success;
    body["message"] = message;
    sendJsonResponse(res, std::move(body), success ? 200 : 500);
}

inline void sendListResponse(crow::response &res, const char *fieldName, const std::vector<uint32_t> &values)
{
    crow::json::wvalue body;
    body[fieldName] = values;
    body["success"] = true;
    sendJsonResponse(res, std::move(body), 200);
}

template <typename T>
inline std::optional<T> readIntegralField(const crow::json::rvalue &json, crow::response &res, const char *field)
{
    if (!json.has(field))
    {
        sendBadRequest(res, std::string("Missing field '") + field + "'");
        return std::nullopt;
    }
    try
    {
        return static_cast<T>(json[field].i());
    }
    catch (const std::exception &)
    {
        sendBadRequest(res, std::string("Invalid numeric field '") + field + "'");
        return std::nullopt;
    }
}

inline std::optional<std::string> readStringField(const crow::json::rvalue &json, crow::response &res, const char *field)
{
    if (!json.has(field))
    {
        sendBadRequest(res, std::string("Missing field '") + field + "'");
        return std::nullopt;
    }
    try
    {
        return std::string(json[field].s());
    }
    catch (const std::exception &)
    {
        sendBadRequest(res, std::string("Invalid string field '") + field + "'");
        return std::nullopt;
    }
}

template <typename T>
inline T readIntegralFieldOrDefault(const crow::json::rvalue &json, const char *field, T fallback)
{
    if (!json.has(field))
    {
        return fallback;
    }
    try
    {
        return static_cast<T>(json[field].i());
    }
    catch (const std::exception &)
    {
        return fallback;
    }
}

inline double readDoubleFieldOrDefault(const crow::json::rvalue &json, const char *field, double fallback)
{
    if (!json.has(field))
    {
        return fallback;
    }
    try
    {
        return json[field].d();
    }
    catch (const std::exception &)
    {
        return fallback;
    }
}
} // namespace KaiwaServer::JsonUtil
