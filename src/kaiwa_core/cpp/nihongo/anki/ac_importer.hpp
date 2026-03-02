/**
 * @file ac_importer.hpp
 * @brief Import pipeline: fetch → parse → normalize → upsert.
 */

#ifndef AC_IMPORTER_HPP
#define AC_IMPORTER_HPP

#include <nihongo/anki/ac_types.h>
#include "ac_protocol.hpp"
#include "ac_store.hpp"
#include "ac_worker.hpp"
#include <atomic>
#include <string>
#include <unordered_map>

namespace Anki
{

    class AcContext;

    /**
     * Handles importing due items from Anki into the local store.
     */
    class AcImporter
    {
    public:
        explicit AcImporter(AcContext &ctx) : ctx_(ctx) {}

        /**
         * Import due items from Anki.
         *
         * 1. findNotes with the given query.
         * 2. Batch notesInfo in chunks of 100.
         * 3. Normalize fields via field mapping.
         * 4. Upsert into study_items.
         * 5. Update sync_meta.
         *
         * @param query   Anki search query (e.g. "deck:Japanese is:due").
         * @param limit   Max items to import (0 = no limit).
         * @param cancel  Cancellation flag.
         * @return        Result with count of imported items.
         */
        AcResult importDue(const std::string &query, int limit,
                           const std::atomic<bool> &cancel);

    private:
        /**
         * Normalize an AnkiNoteInfo into a StudyItemData using field mapping.
         * Returns nullopt if surface is empty.
         */
        std::optional<StudyItemData> normalize(const AnkiNoteInfo &note) const;

        AcContext &ctx_;
        std::string importedDeckName_;                          ///< Deck name extracted from import query
        std::unordered_map<int64_t, std::string> noteIdToDeck_; ///< noteId → real deck name from cardsInfo
    };

} // namespace Anki

#endif // AC_IMPORTER_HPP
