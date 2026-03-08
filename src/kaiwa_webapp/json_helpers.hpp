/**
 * @file json_helpers.hpp
 * @brief JSON serialization helpers for API responses
 */

#ifndef KAIWA_BOT_MINIAPP_JSON_HELPERS_HPP
#define KAIWA_BOT_MINIAPP_JSON_HELPERS_HPP

#include <crow.h>
#include "models.hpp"
#include "core_wrapper.hpp"

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Convert Sense to Crow JSON object
         */
        crow::json::wvalue toJson(const Sense &sense);

        /**
         * @brief Convert DictionaryEntryResponse to Crow JSON object
         */
        crow::json::wvalue toJson(const DictionaryEntryResponse &entry);

        /**
         * @brief Convert DictionaryEntry (from core_wrapper) to DictionaryEntryResponse
         */
        DictionaryEntryResponse toDictionaryEntryResponse(const DictionaryEntry &entry);

        /**
         * @brief Convert ExampleSentence to Crow JSON object
         */
        crow::json::wvalue toJson(const ExampleSentence &example);

        /**
         * @brief Convert ErrorResponse to Crow JSON object
         */
        crow::json::wvalue toJson(const ErrorResponse &error);

        /**
         * @brief Convert ResponseMetadata to Crow JSON object
         */
        crow::json::wvalue toJson(const ResponseMetadata &metadata);

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_JSON_HELPERS_HPP
