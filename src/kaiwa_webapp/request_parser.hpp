/**
 * @file request_parser.hpp
 * @brief HTTP request parsing and validation
 */

#ifndef KAIWA_BOT_MINIAPP_REQUEST_PARSER_HPP
#define KAIWA_BOT_MINIAPP_REQUEST_PARSER_HPP

#include <crow.h>
#include "models.hpp"
#include <optional>
#include <string>

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Parse and validate search query from HTTP request
         * @param req Crow HTTP request object
         * @return SearchQuery if valid, std::nullopt if validation fails
         *
         * Validation rules:
         * - query parameter 'q' must be present, non-empty, <= 200 chars, valid UTF-8
         * - mode parameter must be exactly "dict" or "example"
         */
        std::optional<SearchQuery> parseSearchQuery(const crow::request &req);

        /**
         * @brief Validate search query parameters
         * @param query The search query string
         * @param mode The search mode string
         * @param error_out Output parameter for error details
         * @return true if valid, false otherwise (with error details in error_out)
         */
        bool validateSearchQuery(
            const std::string &query,
            const std::string &mode,
            ErrorResponse &error_out);

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_REQUEST_PARSER_HPP
