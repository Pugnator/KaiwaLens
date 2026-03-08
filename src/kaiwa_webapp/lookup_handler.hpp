/**
 * @file lookup_handler.hpp
 * @brief Dictionary lookup endpoint handler
 */

#ifndef KAIWA_BOT_MINIAPP_LOOKUP_HANDLER_HPP
#define KAIWA_BOT_MINIAPP_LOOKUP_HANDLER_HPP

#include <crow.h>
#include "models.hpp"

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Handle dictionary lookup requests
         * @param req Crow HTTP request
         * @return Crow HTTP response with JSON results or error
         *
         * Endpoint: GET /api/lookup?q=<query>&mode=<dict|example>
         *
         * Success (200):
         * {
         *   "results": [ { "headword": "食べる", "readings": [...], ... } ],
         *   "metadata": { "query": "食べる", "mode": "dict", ... }
         * }
         *
         * Error (400/500):
         * {
         *   "error": "Invalid mode parameter",
         *   "details": "Mode must be 'dict' or 'example'",
         *   "code": "INVALID_MODE"
         * }
         */
        crow::response handleLookup(const crow::request &req);

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_LOOKUP_HANDLER_HPP
