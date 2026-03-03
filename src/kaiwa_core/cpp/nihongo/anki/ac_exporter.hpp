/**
 * @file ac_exporter.hpp
 * @brief Add-note pipeline: build → check duplicate → send.
 */

#ifndef AC_EXPORTER_HPP
#define AC_EXPORTER_HPP

#include <nihongo/anki/ac_types.h>
#include "ac_protocol.hpp"
#include "ac_store.hpp"
#include "ac_worker.hpp"
#include <atomic>
#include <functional>
#include <string>
#include <vector>

namespace Anki
{

    class AcContext;

    /**
     * Handles adding notes to Anki with 3-layer deduplication.
     */
    class AcExporter
    {
    public:
        explicit AcExporter(AcContext &ctx) : ctx_(ctx) {}

        /**
         * Add a single note to Anki.
         *
         * 1. Check local DB for duplicate (surface + deck).
         * 2. Check Anki via findNotes for remote duplicate.
         * 3. Send addNote with allowDuplicate=false.
         *
         * @param note     Note fields.
         * @param cancel   Cancellation flag.
         * @return         Result with note_id on success, AC_ERR_DUPLICATE if exists.
         */
        AcResult addNote(const AcNoteFields &note, const std::atomic<bool> &cancel);

        /**
         * Add a batch of notes to Anki with progress and cancellation.
         *
         * Pre-fetches existing notes for dedup optimization.
         *
         * @param notes    Array of note fields.
         * @param count    Number of notes.
         * @param cancel   Cancellation flag.
         * @return         Result with count of successfully added notes.
         */
        AcResult addBatch(const AcNoteFields *notes, int count, std::atomic<bool> &cancel);

    private:
        std::string resolveField(const AcNoteFields & /*note*/, const char *val,
                                 const std::string &def) const;
        std::map<std::string, std::string, std::less<>> buildFieldMap(const AcNoteFields &note) const;
        std::vector<std::string> buildTags(const AcNoteFields &note) const;

        AcContext &ctx_;
    };

} // namespace Anki

#endif // AC_EXPORTER_HPP
