/**
 * @file ac_store.hpp
 * @brief SQLite repository for AnkiConnect study items and exported notes.
 */

#ifndef AC_STORE_HPP
#define AC_STORE_HPP

#include <nihongo/anki/ac_types.h>
#include <SQLiteCpp/SQLiteCpp.h>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace Anki
{

    /**
     * Internal StudyItem representation for C++ code.
     */
    struct StudyItemData
    {
        int64_t id = 0;
        int64_t ankiNoteId = 0;
        std::string modelName;
        std::string deckName;
        std::string surface;
        std::string reading;
        std::string meaning;
        std::string exampleJa;
        std::string exampleEn;
        std::string partsOfSpeech;
        std::string tags;
        std::string jlptLevel;
        std::string ankiCardIds;
        int64_t ankiMod = 0;
    };

    /**
     * Internal ExportedNote representation.
     */
    struct ExportedNoteData
    {
        int64_t id = 0;
        int64_t ankiNoteId = 0;
        std::string deckName;
        std::string modelName;
        std::string surface;
        std::string reading;
        std::string meaning;
        std::string tags;
        std::string status; // "pending", "confirmed", "failed", "duplicate"
        std::string errorMessage;
    };

    /**
     * SQLite repository for the AnkiConnect integration library.
     *
     * Manages three tables: study_items, exported_notes, sync_meta.
     * Thread-safe via internal mutex.
     */
    class AcStore
    {
    public:
        /**
         * Open or create the database at the given path.
         * Creates schema if needed, runs migrations if version is old.
         *
         * @param dbPath  Path to the SQLite database file.
         * @throws std::runtime_error on DB errors.
         */
        explicit AcStore(const std::string &dbPath);
        ~AcStore() = default;

        // ──────── Study Items (Import/Read Path) ────────

        /** Insert or update a study item keyed on anki_note_id. */
        void insertOrReplaceStudyItem(const StudyItemData &item);

        /** Query study items with optional filters. Ordered by anki_note_id ASC. */
        std::vector<StudyItemData> queryStudyItems(const std::string &deckFilter = "",
                                                   const std::string &tagFilter = "",
                                                   int limit = 0);

        /** Get total count of study items (with optional deck filter). */
        int getStudyItemCount(const std::string &deckFilter = "");

        /** Get distinct deck names stored in the local DB. */
        std::vector<std::string> getDistinctDeckNames();

        /** Get a single study item by local DB ID. */
        std::optional<StudyItemData> getStudyItemById(int64_t localId);

        // ──────── Exported Notes (Write Path) ────────

        /** Insert a new exported note with status 'pending'. Returns row ID. */
        int64_t insertExportedNote(const ExportedNoteData &note);

        /** Update exported note status and optional anki_note_id/error. */
        void updateExportedNoteStatus(int64_t rowId, const std::string &status,
                                      int64_t ankiNoteId = 0,
                                      const std::string &errorMessage = "");

        /** Check if an exported note exists with surface+deck and non-failed status. */
        bool findExportedNote(const std::string &surface, const std::string &deckName);

        // ──────── Sync Meta ────────

        /** Read a metadata value. Returns empty string if not found. */
        std::string readSyncMeta(const std::string &key);

        /** Write a metadata key-value pair (upsert). */
        void writeSyncMeta(const std::string &key, const std::string &value);

        /** Get the current schema version. */
        int getSchemaVersion();

    private:
        void createSchema();
        void runMigrations();

        std::unique_ptr<SQLite::Database> db_;
        mutable std::mutex mutex_;
    };

} // namespace Anki

#endif // AC_STORE_HPP
