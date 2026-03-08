/**
 * @file json_helpers.cc
 * @brief JSON serialization implementation
 */

#include "json_helpers.hpp"

namespace KaiwaLens
{
    namespace MiniApp
    {

        crow::json::wvalue toJson(const Sense &sense)
        {
            crow::json::wvalue json;

            json["gloss"] = sense.gloss;
            json["pos"] = sense.pos;

            // Tags array
            json["tags"] = crow::json::wvalue::list();
            for (size_t i = 0; i < sense.tags.size(); ++i)
            {
                json["tags"][i] = sense.tags[i];
            }

            return json;
        }

        crow::json::wvalue toJson(const DictionaryEntryResponse &entry)
        {
            crow::json::wvalue json;

            json["headword"] = entry.headword;

            // Readings array
            json["readings"] = crow::json::wvalue::list();
            for (size_t i = 0; i < entry.readings.size(); ++i)
            {
                json["readings"][i] = entry.readings[i];
            }

            // Senses array (with nested structure)
            json["senses"] = crow::json::wvalue::list();
            for (size_t i = 0; i < entry.senses.size(); ++i)
            {
                json["senses"][i] = toJson(entry.senses[i]);
            }

            json["frequency"] = entry.frequency;
            json["jlpt_level"] = entry.jlpt_level;

            return json;
        }

        DictionaryEntryResponse toDictionaryEntryResponse(const DictionaryEntry &entry)
        {
            DictionaryEntryResponse response;

            response.headword = entry.headword;
            response.readings = entry.readings;
            response.frequency = entry.frequency;
            response.jlpt_level = entry.jlpt_level;

            // Convert flat glosses and pos_tags to structured Senses
            // Simple conversion: create one sense per gloss
            for (size_t i = 0; i < entry.glosses.size(); ++i)
            {
                Sense sense;
                sense.gloss = entry.glosses[i];
                sense.pos = i < entry.pos_tags.size() ? entry.pos_tags[i] : "unknown";
                // Tags are empty in this simple conversion
                response.senses.push_back(sense);
            }

            return response;
        }

        crow::json::wvalue toJson(const ExampleSentence &example)
        {
            crow::json::wvalue json;

            json["japanese"] = example.japanese;
            json["english"] = example.english;
            json["reading"] = example.reading;
            json["source"] = example.source;
            json["matched_word"] = example.matched_word;

            return json;
        }

        crow::json::wvalue toJson(const ErrorResponse &error)
        {
            crow::json::wvalue json;

            json["error"] = error.error;
            json["details"] = error.details;
            json["code"] = error.code;

            return json;
        }

        crow::json::wvalue toJson(const ResponseMetadata &metadata)
        {
            crow::json::wvalue json;

            json["query"] = metadata.query;
            json["mode"] = metadata.mode;
            json["result_count"] = metadata.result_count;
            json["latency_ms"] = metadata.latency_ms;
            json["from_cache"] = metadata.from_cache;

            return json;
        }

    } // namespace MiniApp
} // namespace KaiwaLens
