/**
 * @file word_info_handler.cc
 * @brief Word grammatical analysis handler implementation
 */

#include "word_info_handler.hpp"
#include "log_wrapper.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include <chrono>

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Convert WordAnalysisResult to Crow JSON
         *
         * Serializes complete analysis including nested conjugation info
         * and conjugation table array.
         */
        static crow::json::wvalue serializeWordAnalysis(const Grammar::WordAnalysisResult &result)
        {
            crow::json::wvalue json;

            // Basic fields
            json["input"] = result.input;
            json["dictionary_form"] = result.dictionary_form;
            json["pos"] = result.pos;
            json["note"] = result.note;

            // Optional confidence field
            if (result.confidence.has_value())
            {
                json["confidence"] = result.confidence.value();
            }

            // Optional conjugation info (nested object)
            if (result.conjugation.has_value())
            {
                const auto &conj = result.conjugation.value();
                crow::json::wvalue conj_json;
                conj_json["tense"] = conj.tense;
                conj_json["polarity"] = conj.polarity;
                conj_json["formality"] = conj.formality;
                conj_json["form_type"] = conj.form_type;
                json["conjugation"] = std::move(conj_json);
            }

            // Conjugation table (array of objects)
            json["conjugation_table"] = crow::json::wvalue::list();
            for (size_t i = 0; i < result.conjugation_table.size(); ++i)
            {
                const auto &form = result.conjugation_table[i];
                crow::json::wvalue form_json;
                form_json["form"] = form.form_label;
                form_json["conjugation"] = form.conjugation;
                json["conjugation_table"][i] = std::move(form_json);
            }

            return json;
        }

        crow::response handleWordInfo(const crow::request &req)
        {
            auto start_time = std::chrono::steady_clock::now();

            // Extract query parameter
            char *query_param = req.url_params.get("q");

            if (!query_param || !*query_param)
            {
                // Missing or empty query parameter - return 400 error
                crow::json::wvalue error;
                error["error"] = "Missing required parameter";
                error["details"] = "Query parameter 'q' is required and must not be empty";
                error["code"] = "MISSING_QUERY";

                crow::response res(400, error);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }

            std::string word(query_param);

            // Security: Limit input length to prevent DoS
            const size_t MAX_WORD_LENGTH = 256;
            if (word.length() > MAX_WORD_LENGTH)
            {
                crow::json::wvalue error;
                error["error"] = "Input too long";
                error["details"] = "Query parameter 'q' must not exceed 256 characters";
                error["code"] = "INPUT_TOO_LONG";

                crow::response res(400, error);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }

            MINIAPP_LOG_Info("Word info request: query='" + word + "'");

            try
            {
                // Perform analysis using WordAnalyzer
                Grammar::WordAnalyzer analyzer;
                auto result = analyzer.analyze(word);

                // Build response JSON
                crow::json::wvalue response;

                // Results array (single element for word analysis)
                response["results"] = crow::json::wvalue::list();
                response["results"][0] = serializeWordAnalysis(result);

                // Metadata
                auto end_time = std::chrono::steady_clock::now();
                auto latency_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
                                      end_time - start_time)
                                      .count();

                crow::json::wvalue metadata;
                metadata["query"] = word;
                metadata["result_count"] = 1;
                metadata["latency_ms"] = static_cast<uint64_t>(latency_ms);
                response["metadata"] = std::move(metadata);

                MINIAPP_LOG_Info("Word analysis completed for '" + word + "' in " +
                                 std::to_string(latency_ms) + "ms (pos=" + result.pos + ")");

                crow::response res(200, response);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }
            catch (const std::exception &e)
            {
                // Analysis failed - return 500 error
                // Security: Log detailed error but don't expose internal details to client
                MINIAPP_LOG_ERROR("Word analysis failed for '" + word + "': " + std::string(e.what()));

                crow::json::wvalue error;
                error["error"] = "Analysis failed";
                error["details"] = "Unable to analyze the provided word. Please try a different word or check the input format.";
                error["code"] = "ANALYSIS_ERROR";

                crow::response res(500, error);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }
            catch (...)
            {
                // Unknown error
                MINIAPP_LOG_ERROR("Word analysis failed for '" + word + "': unknown error");

                crow::json::wvalue error;
                error["error"] = "Analysis failed";
                error["details"] = "An unknown error occurred during analysis";
                error["code"] = "UNKNOWN_ERROR";

                crow::response res(500, error);
                res.add_header("Access-Control-Allow-Origin", "*");
                res.add_header("Content-Type", "application/json");
                return res;
            }
        }

    } // namespace MiniApp
} // namespace KaiwaLens
