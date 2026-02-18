/**
 * @file core_wrapper.cc
 * @brief Thread-safe kaiwa_core wrapper implementation
 */

#include "core_wrapper.hpp"
#include "log_wrapper.hpp"
#include <stdexcept>
#include <algorithm>
#include <set>

namespace KaiwaLens
{
    namespace MiniApp
    {

        CoreWrapper &CoreWrapper::getInstance()
        {
            static CoreWrapper instance;
            return instance;
        }

        CoreWrapper::CoreWrapper()
        {
            try
            {
                initialize();
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_Error("CoreWrapper initialization failed: " + std::string(e.what()));
                throw;
            }
        }

        void CoreWrapper::initialize()
        {
            std::lock_guard<std::mutex> lock(mutex_);

            if (initialized_)
            {
                return;
            }

            MINIAPP_LOG_Info("Initializing kaiwa_core wrapper...");

            try
            {
                // Initialize DictSearch (manages its own database connections)
                dict_search_ = std::make_unique<Search::DictSearch>();
                dict_search_->preload();

                initialized_ = true;
                MINIAPP_LOG_info("CoreWrapper initialized successfully");
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_error("Failed to initialize DictSearch: {}", e.what());
                throw std::runtime_error("CoreWrapper initialization failed: " + std::string(e.what()));
            }
        }

        bool CoreWrapper::isReady() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return initialized_ && dict_search_ != nullptr;
        }

        std::vector<DictionaryEntry> CoreWrapper::searchDictionary(const std::string &query)
        {
            if (!isValidUtf8(query))
            {
                throw std::runtime_error("Invalid UTF-8 in query");
            }

            std::lock_guard<std::mutex> lock(mutex_);

            if (!initialized_ || !dict_search_ || !dict_search_->jmdict)
            {
                throw std::runtime_error("CoreWrapper not initialized");
            }

            std::vector<DictionaryEntry> results;

            try
            {
                MINIAPP_LOG_debug("Dictionary search: '{}'", query);

                // Search by both kanji and reading
                auto ids = dict_search_->jmdict->id_by_kanji(query);
                auto read_ids = dict_search_->jmdict->id_by_reading(query);
                ids.insert(ids.end(), read_ids.begin(), read_ids.end());

                // Also try English search
                auto gloss_ids = dict_search_->jmdict->id_by_glossary(query);
                ids.insert(ids.end(), gloss_ids.begin(), gloss_ids.end());

                // Remove duplicates
                std::set<uint32_t> unique_ids(ids.begin(), ids.end());

                // Convert each ID to a DictionaryEntry
                for (const auto &id : unique_ids)
                {
                    DictionaryEntry dict_entry;

                    auto kanji_list = dict_search_->jmdict->kanji_by_id(id);
                    dict_entry.headword = kanji_list.empty() ? "" : kanji_list[0];

                    if (dict_entry.headword.empty())
                    {
                        auto reading_list = dict_search_->jmdict->reading_by_id(id);
                        dict_entry.headword = reading_list.empty() ? "" : reading_list[0];
                    }

                    dict_entry.readings = dict_search_->jmdict->reading_by_id(id);
                    dict_entry.glosses = dict_search_->jmdict->gloss_by_id(id);
                    dict_entry.pos_tags = dict_search_->jmdict->pos_by_id(id);

                    // Frequency/JLPT would require additional lookups - not implemented yet
                    dict_entry.frequency = 0;
                    dict_entry.jlpt_level = "";

                    if (!dict_entry.headword.empty())
                    {
                        results.push_back(std::move(dict_entry));
                    }
                }

                MINIAPP_LOG_debug("Found {} dictionary entries for '{}'", results.size(), query);
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_error("Dictionary search error: {}", e.what());
                throw std::runtime_error("Dictionary search failed: " + std::string(e.what()));
            }

            return results;
        }

        std::vector<ExampleSentence> CoreWrapper::searchExamples(
            const std::string &query,
            size_t max_results)
        {
            if (!isValidUtf8(query))
            {
                throw std::runtime_error("Invalid UTF-8 in query");
            }

            std::lock_guard<std::mutex> lock(mutex_);

            if (!initialized_ || !dict_search_ || !dict_search_->example)
            {
                throw std::runtime_error("CoreWrapper not initialized");
            }

            std::vector<ExampleSentence> results;

            try
            {
                MINIAPP_LOG_debug("Example search: '{}' (max: {})", query, max_results);

                // Search examples by plain form (Japanese text)
                auto japanese_ids = dict_search_->example->examples_for_plain_form(query, max_results);

                // Also search by English text
                auto english_ids = dict_search_->example->examples_by_english_text(query, max_results);

                // Combine both result sets
                std::vector<uint32_t> all_ids = japanese_ids;
                all_ids.insert(all_ids.end(), english_ids.begin(), english_ids.end());

                // Remove duplicates while preserving order (Japanese results first)
                std::set<uint32_t> seen;
                std::vector<uint32_t> unique_ids;
                for (const auto &id : all_ids)
                {
                    if (seen.insert(id).second)
                    {
                        unique_ids.push_back(id);
                    }
                }

                // Convert example IDs to ExampleSentence format
                for (const auto &id : unique_ids)
                {
                    ExampleSentence ex;

                    ex.japanese = dict_search_->example->tatoeba_example(id);

                    // Get English translation
                    auto eng_translations = dict_search_->example->tatoeba_translation_eng(id);
                    ex.english = eng_translations.empty() ? "" : eng_translations[0];

                    ex.reading = ""; // Tatoeba doesn't store readings
                    ex.source = "Tatoeba";
                    ex.matched_word = query;

                    if (!ex.japanese.empty() && !ex.english.empty())
                    {
                        results.push_back(std::move(ex));
                    }

                    if (results.size() >= max_results)
                    {
                        break;
                    }
                }

                MINIAPP_LOG_debug("Found {} examples for '{}'", results.size(), query);
            }
            catch (const std::exception &e)
            {
                MINIAPP_LOG_error("Example search error: {}", e.what());
                throw std::runtime_error("Example search failed: " + std::string(e.what()));
            }

            return results;
        }

        bool CoreWrapper::isValidUtf8(const std::string &str)
        {
            const unsigned char *bytes = reinterpret_cast<const unsigned char *>(str.c_str());
            size_t i = 0;
            size_t len = str.length();

            while (i < len)
            {
                unsigned char c = bytes[i];

                // ASCII (0x00-0x7F)
                if (c <= 0x7F)
                {
                    i++;
                    continue;
                }

                // 2-byte sequence (0xC2-0xDF)
                if (c >= 0xC2 && c <= 0xDF)
                {
                    if (i + 1 >= len)
                        return false;
                    if ((bytes[i + 1] & 0xC0) != 0x80)
                        return false;
                    i += 2;
                    continue;
                }

                // 3-byte sequence (0xE0-0xEF)
                if (c >= 0xE0 && c <= 0xEF)
                {
                    if (i + 2 >= len)
                        return false;
                    if ((bytes[i + 1] & 0xC0) != 0x80)
                        return false;
                    if ((bytes[i + 2] & 0xC0) != 0x80)
                        return false;

                    // Check for overlong encodings and surrogates
                    if (c == 0xE0 && bytes[i + 1] < 0xA0)
                        return false;
                    if (c == 0xED && bytes[i + 1] >= 0xA0)
                        return false;

                    i += 3;
                    continue;
                }

                // 4-byte sequence (0xF0-0xF4)
                if (c >= 0xF0 && c <= 0xF4)
                {
                    if (i + 3 >= len)
                        return false;
                    if ((bytes[i + 1] & 0xC0) != 0x80)
                        return false;
                    if ((bytes[i + 2] & 0xC0) != 0x80)
                        return false;
                    if ((bytes[i + 3] & 0xC0) != 0x80)
                        return false;

                    // Check for overlong encodings and values > U+10FFFF
                    if (c == 0xF0 && bytes[i + 1] < 0x90)
                        return false;
                    if (c == 0xF4 && bytes[i + 1] >= 0x90)
                        return false;

                    i += 4;
                    continue;
                }

                // Invalid UTF-8 byte
                return false;
            }

            return true;
        }

    } // namespace MiniApp
} // namespace KaiwaLens
