/**
 * @file models.hpp
 * @brief Data models for Mini App API requests and responses
 */

#ifndef KAIWA_BOT_MINIAPP_MODELS_HPP
#define KAIWA_BOT_MINIAPP_MODELS_HPP

#include <string>
#include <vector>
#include <cstdint>
#include <optional>

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Search query from frontend
         */
        struct SearchQuery
        {
            std::string query;                 // Search term
            std::string mode;                  // "dict" or "example"
            std::optional<size_t> max_results; // Maximum number of results (for examples)
            uint64_t timestamp;                // Request timestamp (ms since epoch)
            int64_t user_id;                   // Telegram user ID (optional)
        };

        /**
         * @brief Word sense (meaning) for dictionary entry
         */
        struct Sense
        {
            std::string gloss;             // English meaning
            std::string pos;               // Part-of-speech tag
            std::vector<std::string> tags; // Additional tags (e.g., "ichidan", "transitive")
        };

        /**
         * @brief Dictionary entry response (enhanced from core_wrapper)
         */
        struct DictionaryEntryResponse
        {
            std::string headword;              // Japanese word
            std::vector<std::string> readings; // Kana readings
            std::vector<Sense> senses;         // Multiple meanings with POS tags
            int frequency;                     // Frequency score (0-1000)
            std::string jlpt_level;            // "N5", "N4", etc.
        };

        /**
         * @brief Example sentence response
         */
        struct ExampleSentenceResponse
        {
            std::string japanese;     // Original Japanese text
            std::string english;      // English translation
            std::string reading;      // Furigana/reading (optional)
            std::string source;       // Attribution
            std::string matched_word; // Which word matched the query
        };

        /**
         * @brief Error response structure
         */
        struct ErrorResponse
        {
            std::string error;   // User-friendly error message
            std::string details; // Technical details
            std::string code;    // Error code (e.g., "INVALID_MODE")
        };

        /**
         * @brief API response metadata
         */
        struct ResponseMetadata
        {
            std::string query;   // Original query
            std::string mode;    // Search mode used
            size_t result_count; // Number of results
            uint64_t latency_ms; // Request processing time
            bool from_cache;     // Whether results came from cache
        };

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_MODELS_HPP
