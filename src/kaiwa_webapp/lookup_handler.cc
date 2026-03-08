/**
 * @file lookup_handler.cc
 * @brief Lookup handler implementation
 */

#include "lookup_handler.hpp"
#include "request_parser.hpp"
#include "core_wrapper.hpp"
#include "json_helpers.hpp"
#include "log_wrapper.hpp"
#include <chrono>

namespace KaiwaLens
{
    namespace MiniApp
    {

        crow::response handleLookup(const crow::request &req)
        {
            auto start_time = std::chrono::steady_clock::now();

            // Parse and validate request
            auto search_query_opt = parseSearchQuery(req);
            if (!search_query_opt)
            {
                ErrorResponse error;
                error.error = "Invalid request parameters";
                error.details = "Failed to parse search query";
                error.code = "INVALID_REQUEST";

                crow::response res(400, toJson(error));
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }

            SearchQuery search_query = *search_query_opt;

            MINIAPP_LOG_Info("Lookup request: query='" + search_query.query + "', mode='" + search_query.mode + "'");

            try
            {
                crow::json::wvalue response;

                if (search_query.mode == "dict")
                {
                    // Dictionary lookup
                    auto &core = CoreWrapper::getInstance();
                    auto dict_entries = core.searchDictionary(search_query.query);

                    // Convert to response format
                    response["results"] = crow::json::wvalue::list();
                    for (size_t i = 0; i < dict_entries.size(); ++i)
                    {
                        auto entry_response = toDictionaryEntryResponse(dict_entries[i]);
                        response["results"][i] = toJson(entry_response);
                    }

                    // Add metadata
                    auto end_time = std::chrono::steady_clock::now();
                    auto latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                          end_time - start_time)
                                          .count();

                    ResponseMetadata metadata;
                    metadata.query = search_query.query;
                    metadata.mode = search_query.mode;
                    metadata.result_count = dict_entries.size();
                    metadata.latency_ms = static_cast<uint64_t>(latency_ms);
                    metadata.from_cache = false;

                    response["metadata"] = toJson(metadata);

                    MINIAPP_LOG_Info("Dictionary lookup completed: " + std::to_string(dict_entries.size()) +
                                     " results in " + std::to_string(latency_ms) + "ms");

                    crow::response res(200, response);
                    res.add_header("Access-Control-Allow-Origin", "*");
                    res.add_header("Content-Type", "application/json");
                    return res;
                }
                else if (search_query.mode == "example")
                {
                    // Example sentence search
                    auto &core = CoreWrapper::getInstance();

                    // Use limit if provided, otherwise default to 10
                    size_t max_results = search_query.max_results.value_or(10);
                    auto examples = core.searchExamples(search_query.query, max_results);

                    // Convert to response format
                    response["results"] = crow::json::wvalue::list();
                    for (size_t i = 0; i < examples.size(); ++i)
                    {
                        response["results"][i] = toJson(examples[i]);
                    }

                    // Add metadata
                    auto end_time = std::chrono::steady_clock::now();
                    auto latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                          end_time - start_time)
                                          .count();

                    ResponseMetadata metadata;
                    metadata.query = search_query.query;
                    metadata.mode = search_query.mode;
                    metadata.result_count = examples.size();
                    metadata.latency_ms = static_cast<uint64_t>(latency_ms);
                    metadata.from_cache = false;

                    response["metadata"] = toJson(metadata);

                    MINIAPP_LOG_Info("Example search completed: " + std::to_string(examples.size()) +
                                     " results in " + std::to_string(latency_ms) + "ms");

                    crow::response res(200, response);
                    res.add_header("Access-Control-Allow-Origin", "*");
                    res.add_header("Content-Type", "application/json");
                    return res;
                }
                else
                {
                    // Should never reach here due to validation
                    ErrorResponse error;
                    error.error = "Invalid mode";
                    error.details = "Mode must be 'dict' or 'example'";
                    error.code = "INVALID_MODE";

                    crow::response res(400, toJson(error));
                    res.add_header("Access-Control-Allow-Origin", "*");
                    res.add_header("Content-Type", "application/json");
                    return res;
                }
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_Error("Lookup handler exception: " + std::string(e.what()));

                ErrorResponse error;
                error.error = "Internal server error";
                error.details = e.what();
                error.code = "CORE_ERROR";

                crow::response res(500, toJson(error));
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }
        }

    } // namespace MiniApp
} // namespace KaiwaLens
