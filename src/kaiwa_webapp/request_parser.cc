/**
 * @file request_parser.cc
 * @brief Request parsing implementation
 */

#include "request_parser.hpp"
#include "core_wrapper.hpp"
#include "log_wrapper.hpp"
#include <chrono>

namespace KaiwaLens
{
    namespace MiniApp
    {

        std::optional<SearchQuery> parseSearchQuery(const crow::request &req)
        {
            // Extract query parameters
            auto query_param = req.url_params.get("q");
            auto mode_param = req.url_params.get("mode");
            auto limit_param = req.url_params.get("limit");

            if (!query_param || !mode_param)
            {
                std::string msg = "Missing required parameters: q=";
                msg += (query_param ? "present" : "missing");
                msg += ", mode=";
                msg += (mode_param ? "present" : "missing");
                MINIAPP_LOG_WARNING("{}", msg);
                return std::nullopt;
            }

            std::string query(query_param);
            std::string mode(mode_param);

            // Validate parameters
            ErrorResponse error;
            if (!validateSearchQuery(query, mode, error))
            {
                MINIAPP_LOG_WARNING("Invalid search query: {}", error.details);
                return std::nullopt;
            }

            // Parse optional limit parameter
            std::optional<size_t> max_results;
            if (limit_param)
            {
                try
                {
                    int limit = std::stoi(limit_param);
                    if (limit > 0 && limit <= 100)
                    {
                        max_results = static_cast<size_t>(limit);
                    }
                    else
                    {
                        MINIAPP_LOG_WARNING("Limit out of range (1-100): {}", limit);
                        max_results = 10; // Use default if invalid
                    }
                }
                catch (const std::exception &)
                {
                    MINIAPP_LOG_WARNING("Invalid limit parameter: {}", limit_param);
                    max_results = 10; // Use default if parse fails
                }
            }

            // Build SearchQuery struct
            SearchQuery search_query;
            search_query.query = query;
            search_query.mode = mode;
            search_query.max_results = max_results;
            search_query.timestamp = std::chrono::duration_cast<std::chrono::milliseconds>(
                                         std::chrono::system_clock::now().time_since_epoch())
                                         .count();
            search_query.user_id = 0; // Not used in current implementation

            return search_query;
        }

        bool validateSearchQuery(
            const std::string &query,
            const std::string &mode,
            ErrorResponse &error_out)
        {
            // Check query is not empty
            if (query.empty())
            {
                error_out.error = "Query cannot be empty";
                error_out.details = "Parameter 'q' must be non-empty";
                error_out.code = "QUERY_EMPTY";
                return false;
            }

            // Check query length (max 200 characters)
            if (query.length() > 200)
            {
                error_out.error = "Query too long";
                error_out.details = "Query must be ≤ 200 characters";
                error_out.code = "QUERY_TOO_LONG";
                return false;
            }

            // Check UTF-8 validity
            if (!CoreWrapper::isValidUtf8(query))
            {
                error_out.error = "Invalid UTF-8";
                error_out.details = "Query contains invalid UTF-8 byte sequences";
                error_out.code = "INVALID_UTF8";
                return false;
            }

            // Check mode is valid
            if (mode != "dict" && mode != "example")
            {
                error_out.error = "Invalid mode parameter";
                error_out.details = "Mode must be 'dict' or 'example'";
                error_out.code = "INVALID_MODE";
                return false;
            }

            return true;
        }

    } // namespace MiniApp
} // namespace KaiwaLens
