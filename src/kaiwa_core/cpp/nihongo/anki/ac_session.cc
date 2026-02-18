/**
 * @file ac_session.cc
 * @brief StudySession implementation with deterministic shuffle.
 */

#include "ac_session.hpp"
#include <algorithm>
#include <chrono>
#include <cstring>
#include <random>
#include <vector>

namespace Anki
{

    namespace
    {

        char *safeStrdup(const std::string &s)
        {
            if (s.empty())
                return nullptr;
            char *p = static_cast<char *>(std::malloc(s.size() + 1));
            if (p)
                std::memcpy(p, s.c_str(), s.size() + 1);
            return p;
        }

    } // anonymous namespace

    AcStudyItem *getSessionItems(AcStore &store, const AcSessionConfig &config,
                                 int *outCount)
    {
        *outCount = 0;

        std::string deckFilter = config.deck_filter ? config.deck_filter : "";
        std::string tagFilter = config.tag_filter ? config.tag_filter : "";

        // Query with limit=0 (no limit), we apply limit after shuffle
        auto items = store.queryStudyItems(deckFilter, tagFilter, 0);

        if (items.empty())
            return nullptr;

        // Apply limit: take first N (they're sorted by anki_note_id ASC from DB)
        if (config.limit > 0 && static_cast<int>(items.size()) > config.limit)
        {
            items.resize(static_cast<size_t>(config.limit));
        }

        // Apply Fisher-Yates shuffle with seeded RNG
        uint32_t seed = config.seed;
        if (seed == 0)
        {
            auto now = std::chrono::system_clock::now();
            seed = static_cast<uint32_t>(
                std::chrono::duration_cast<std::chrono::milliseconds>(
                    now.time_since_epoch())
                    .count());
        }

        std::mt19937 rng(seed);
        for (int i = static_cast<int>(items.size()) - 1; i > 0; --i)
        {
            std::uniform_int_distribution<int> dist(0, i);
            int j = dist(rng);
            std::swap(items[static_cast<size_t>(i)], items[static_cast<size_t>(j)]);
        }

        // Allocate heap array
        auto *result = static_cast<AcStudyItem *>(
            std::calloc(items.size(), sizeof(AcStudyItem)));
        if (!result)
            return nullptr;

        for (size_t i = 0; i < items.size(); ++i)
        {
            result[i].surface = safeStrdup(items[i].surface);
            result[i].reading = safeStrdup(items[i].reading);
            result[i].meaning = safeStrdup(items[i].meaning);
            result[i].example_ja = safeStrdup(items[i].exampleJa);
            result[i].example_en = safeStrdup(items[i].exampleEn);
            result[i].parts_of_speech = safeStrdup(items[i].partsOfSpeech);
            result[i].tags = safeStrdup(items[i].tags);
            result[i].jlpt_level = safeStrdup(items[i].jlptLevel);
            result[i].deck = safeStrdup(items[i].deckName);
            result[i].model = safeStrdup(items[i].modelName);
            result[i].anki_note_id = items[i].ankiNoteId;
            result[i].local_id = items[i].id;
        }

        *outCount = static_cast<int>(items.size());
        return result;
    }

} // namespace Anki
