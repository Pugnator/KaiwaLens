/**
 * @file core_wrapper.hpp
 * @brief Thread-safe wrapper for kaiwa_core dictionary access
 *
 * Provides synchronized access to Nihongo::CorpusBase for concurrent HTTP requests.
 */

#ifndef KAIWA_BOT_MINIAPP_CORE_WRAPPER_HPP
#define KAIWA_BOT_MINIAPP_CORE_WRAPPER_HPP

#include "kaiwalens.hpp"
#include <memory>
#include <mutex>
#include <string>
#include <vector>
#include <optional>

namespace KaiwaLens
{
    namespace MiniApp
    {

        /**
         * @brief Dictionary entry result from lookup
         */
        struct DictionaryEntry
        {
            std::string headword;              // Japanese word
            std::vector<std::string> readings; // Kana readings
            std::vector<std::string> glosses;  // English meanings
            std::vector<std::string> pos_tags; // Part-of-speech tags
            int frequency;                     // Frequency score (0-1000, 0=unknown)
            std::string jlpt_level;            // "N5", "N4", etc. (empty if unknown)
        };

        /**
         * @brief Example sentence result from search
         */
        struct ExampleSentence
        {
            std::string japanese;     // Original Japanese text
            std::string english;      // English translation
            std::string reading;      // Furigana/reading (optional)
            std::string source;       // Attribution (e.g., "Tatoeba")
            std::string matched_word; // Which word matched the query
        };

        /**
         * @brief Thread-safe wrapper for kaiwa_core dictionary operations
         *
         * Singleton pattern - use getInstance() to access.
         * All public methods are thread-safe via internal mutex.
         */
        class CoreWrapper
        {
        public:
            /**
             * @brief Get singleton instance
             * @return Reference to global CoreWrapper instance
             */
            static CoreWrapper &getInstance();

            // Prevent copying and moving
            CoreWrapper(const CoreWrapper &) = delete;
            CoreWrapper &operator=(const CoreWrapper &) = delete;
            CoreWrapper(CoreWrapper &&) = delete;
            CoreWrapper &operator=(CoreWrapper &&) = delete;

            /**
             * @brief Search for dictionary entries matching query
             * @param query Japanese or English search term (UTF-8)
             * @return Vector of matching dictionary entries (may be empty)
             * @throws std::runtime_error on database errors
             */
            std::vector<DictionaryEntry> searchDictionary(const std::string &query);

            /**
             * @brief Search for example sentences containing query
             * @param query Japanese word or phrase to find in examples
             * @param max_results Maximum number of examples to return (default: 10)
             * @return Vector of example sentences (may be empty)
             * @throws std::runtime_error on database errors
             */
            std::vector<ExampleSentence> searchExamples(
                const std::string &query,
                size_t max_results = 10);

            /**
             * @brief Validate UTF-8 encoding of string
             * @param str String to validate
             * @return true if valid UTF-8, false otherwise
             */
            static bool isValidUtf8(const std::string &str);

            /**
             * @brief Check if kaiwa_core is initialized and ready
             * @return true if database accessible, false otherwise
             */
            bool isReady() const;

        private:
            /**
             * @brief Private constructor (singleton pattern)
             */
            CoreWrapper();

            /**
             * @brief Initialize kaiwa_core and database connection
             * @throws std::runtime_error if initialization fails
             */
            void initialize();

            // Mutex for thread-safe access
            mutable std::mutex mutex_;

            // kaiwa_core dictionary search instance
            std::unique_ptr<Search::DictSearch> dict_search_;

            // Initialization state
            bool initialized_{false};
        };

    } // namespace MiniApp
} // namespace KaiwaLens

#endif // KAIWA_BOT_MINIAPP_CORE_WRAPPER_HPP
