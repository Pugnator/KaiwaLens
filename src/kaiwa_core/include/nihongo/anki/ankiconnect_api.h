/**
 * @file ankiconnect_api.h
 * @brief Public C API for the AnkiConnect integration library.
 *
 * This is the only header consumers need. It provides a flat extern "C"
 * interface for communicating with Anki Desktop via the AnkiConnect add-on.
 *
 * Thread safety: All functions are safe to call from any thread. Only one
 * async operation runs at a time; triggering a second returns AC_ERR_BUSY.
 * Callbacks are invoked on the worker thread.
 *
 * Memory ownership: Pointers returned by query functions (ac_get_session_items,
 * ac_get_item, ac_get_deck_names, etc.) are heap-allocated and must be freed
 * by the corresponding ac_free_* function.
 */

#ifndef ANKICONNECT_API_H
#define ANKICONNECT_API_H

#include "ac_types.h"
#include <stdint.h>

/* DLL export/import for Windows; visibility for GCC/Clang. dllexport only
 * while building the core itself — consumers must see dllimport, which this
 * always-export version got wrong (#366). Same switch KAIWA_API uses. */
#ifndef AC_API
#ifdef _WIN32
#ifdef KAIWA_CORE_BUILD
#define AC_API __declspec(dllexport)
#else
#define AC_API __declspec(dllimport)
#endif
#else
#define AC_API __attribute__((visibility("default")))
#endif
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    /* ═══════════════════════════ Lifecycle ═══════════════════════════════════ */

    /**
     * @brief Create a new AnkiConnect context.
     *
     * Opens (or creates) the SQLite database at `db_path`, initializes schema,
     * and starts the worker thread.
     *
     * @param db_path  Path to the ankiconnect.db3 file (created if absent).
     * @return         Opaque handle, or NULL on failure.
     */
    AC_API AcHandle ac_create(const char *db_path);

    /**
     * @brief Destroy an AnkiConnect context.
     *
     * Cancels any in-progress operation, stops the worker thread, closes the DB,
     * and frees all resources. Safe to pass NULL.
     *
     * @param ctx  Handle returned by ac_create().
     */
    AC_API void ac_destroy(AcHandle ctx);

    /* ═══════════════════════════ Configuration ═══════════════════════════════ */

    /**
     * @brief Set the AnkiConnect endpoint.
     *
     * @param ctx        Valid handle.
     * @param host       Hostname or IP (default: "127.0.0.1"). Must be localhost.
     * @param port       Port number (default: 8765).
     * @param timeout_ms HTTP timeout in milliseconds (default: 5000).
     */
    AC_API void ac_configure(AcHandle ctx, const char *host, int32_t port, int32_t timeout_ms);

    /**
     * @brief Set default deck, model, and tag prefix for add-note operations.
     *
     * @param ctx        Valid handle.
     * @param deck       Default deck name (e.g. "Japanese").
     * @param model      Default model/note type (e.g. "KaiwaLens Vocab").
     * @param tag_prefix Tag prefix for auto-generated tags (e.g. "kaiwalens").
     */
    AC_API void ac_set_defaults(AcHandle ctx, const char *deck, const char *model, const char *tag_prefix);

    /**
     * @brief Set a field mapping from StudyItem field to Anki field name.
     *
     * @param ctx             Valid handle.
     * @param field           One of: "surface", "reading", "meaning",
     *                        "example_ja", "example_en".
     * @param anki_field_name The Anki note type field name (e.g. "Expression").
     */
    AC_API void ac_set_field_mapping(AcHandle ctx, const char *field, const char *anki_field_name);

    /**
     * @brief Register a progress callback.
     *
     * @param ctx       Valid handle.
     * @param cb        Progress callback function (NULL to unregister).
     * @param user_data Opaque pointer passed to the callback.
     */
    AC_API void ac_set_progress_callback(AcHandle ctx, AcProgressCallback cb, void *user_data);

    /**
     * @brief Register a log callback.
     *
     * @param ctx       Valid handle.
     * @param cb        Log callback function (NULL to unregister).
     * @param user_data Opaque pointer passed to the callback.
     */
    AC_API void ac_set_log_callback(AcHandle ctx, AcLogCallback cb, void *user_data);

    /* ═══════════════════════════ Connection ══════════════════════════════════ */

    /**
     * @brief Check the AnkiConnect connection (synchronous, blocks).
     *
     * @param ctx  Valid handle.
     * @return     Connection status.
     */
    AC_API AcStatus ac_check_connection(AcHandle ctx);

    /**
     * @brief Get the cached AnkiConnect version.
     *
     * Valid after a successful ac_check_connection().
     *
     * @param ctx  Valid handle.
     * @return     Version number, or 0 if not yet checked.
     */
    AC_API int32_t ac_get_version(AcHandle ctx);

    /**
     * @brief Get available deck names from Anki (synchronous).
     *
     * @param ctx    Valid handle.
     * @param names  Output: pointer to array of strings. Caller frees via
     *               ac_free_strings().
     * @return       Number of decks, or -1 on error.
     */
    AC_API int32_t ac_get_deck_names(AcHandle ctx, char ***names);

    /**
     * @brief Deck names from the LOCAL cache — never contacts Anki.
     *
     * Every deck the imported cards belong to. Use when Anki is not running:
     * the word pool is built from the same local table, so filtering by a
     * cached deck name gives a real pool offline.
     *
     * @param ctx    Valid handle.
     * @param names  Output: pointer to array of strings. Caller frees via
     *               ac_free_strings().
     * @return       Number of decks, or -1 on error.
     */
    AC_API int32_t ac_get_cached_deck_names(AcHandle ctx, char ***names);

    /**
     * @brief Seconds since the last completed import.
     *
     * Lets a caller decide whether a full re-sync is worth its seconds. The
     * importer has always written this stamp; nothing read it, so every
     * launch re-imported every card.
     *
     * @param ctx  Valid handle.
     * @return     Seconds, or -1 if no import has ever completed.
     */
    AC_API int64_t ac_seconds_since_last_import(AcHandle ctx);

    /**
     * @brief Is a full re-import due?
     *
     * Applies the cache-age rule to this handle's stored timestamp, so the
     * decision lives in one tested place instead of at each call site.
     *
     * @param ctx              Valid handle.
     * @param max_age_seconds  Staleness allowed before a sync is due.
     *                         Zero or negative always syncs.
     * @return                 1 to sync, 0 to keep the cache.
     */
    AC_API int32_t ac_should_resync(AcHandle ctx, int64_t max_age_seconds);

    /**
     * @brief Get available model/note type names from Anki (synchronous).
     *
     * @param ctx    Valid handle.
     * @param names  Output: pointer to array of strings. Caller frees via
     *               ac_free_strings().
     * @return       Number of models, or -1 on error.
     */
    AC_API int32_t ac_get_model_names(AcHandle ctx, char ***names);

    /**
     * @brief Create a new deck in Anki (synchronous).
     *
     * Creates the deck if it doesn't exist. Nested decks use "::" separator
     * (e.g. "Parent::Child").
     *
     * @param ctx        Valid handle.
     * @param deck_name  Name of the deck to create.
     * @return           1 on success, 0 on failure.
     */
    AC_API int32_t ac_create_deck(AcHandle ctx, const char *deck_name);

    /**
     * @brief Make sure the KaiwaLens note type exists in Anki (synchronous).
     *
     * Creates "KaiwaLens Vocab" (its fields, card template and styling)
     * when Anki does not have it; an existing one is left as it is, so a
     * learner's own changes to it survive.
     *
     * @param ctx  Valid handle.
     * @return     1 when the note type exists afterwards, 0 on failure.
     */
    AC_API int32_t ac_ensure_kaiwa_note_type(AcHandle ctx);

    /**
     * @brief Get field names for a specific model (synchronous).
     *
     * @param ctx     Valid handle.
     * @param model   Model name to query.
     * @param fields  Output: pointer to array of strings. Caller frees via
     *                ac_free_strings().
     * @return        Number of fields, or -1 on error.
     */
    AC_API int32_t ac_get_model_fields(AcHandle ctx, const char *model, char ***fields);

    /**
     * @brief Free a string array returned by ac_get_deck_names, etc.
     *
     * @param names  Pointer to array returned by the library.
     * @param count  Number of elements.
     */
    AC_API void ac_free_strings(char **names, int32_t count);

    /* ═══════════════════════════ Import (Async) ══════════════════════════════ */

    /**
     * @brief Trigger import of due items from Anki (async, non-blocking).
     *
     * @param ctx    Valid handle.
     * @param query  Anki search string (NULL → "is:due").
     * @param limit  Max notes to fetch (0 = no limit).
     * @return       AC_OK if enqueued, AC_ERR_BUSY if occupied.
     */
    AC_API AcErrorCode ac_import_due(AcHandle ctx, const char *query, int32_t limit);

    /* ═══════════════════════════ Add Note (Async) ════════════════════════════ */

    /**
     * @brief Add a single note to Anki (async, non-blocking).
     *
     * With 3-layer deduplication: local DB, remote findNotes, addNote param.
     *
     * @param ctx   Valid handle.
     * @param note  Note fields. `surface` is required.
     * @return      AC_OK if enqueued, AC_ERR_BUSY if occupied.
     */
    AC_API AcErrorCode ac_add_note(AcHandle ctx, const AcNoteFields *note);

    /**
     * @brief Add a batch of notes to Anki (async, reports progress).
     *
     * Pre-fetches existing notes for dedup optimization. Cancellable.
     *
     * @param ctx    Valid handle.
     * @param notes  Array of note fields.
     * @param count  Number of notes in the array.
     * @return       AC_OK if enqueued, AC_ERR_BUSY if occupied.
     */
    AC_API AcErrorCode ac_add_notes_batch(AcHandle ctx, const AcNoteFields *notes, int32_t count);

    /* ═══════════════════════════ Control ═════════════════════════════════════ */

    /**
     * @brief Cancel the in-progress async operation.
     *
     * The current operation stops at the next cancellation checkpoint.
     * Result will have error_code = AC_ERR_CANCELLED with partial count.
     *
     * @param ctx  Valid handle.
     */
    AC_API void ac_cancel(AcHandle ctx);

    /**
     * @brief Check if an async operation is currently running.
     *
     * @param ctx  Valid handle.
     * @return     1 if busy, 0 if idle.
     */
    AC_API int32_t ac_is_busy(AcHandle ctx);

    /**
     * @brief Get the result of the last completed async operation.
     *
     * @param ctx  Valid handle.
     * @return     Copy of the last result. error_message is valid until the next
     *             async operation completes.
     */
    AC_API AcResult ac_get_last_result(AcHandle ctx);

    /**
     * @brief Get the last error message.
     *
     * @param ctx  Valid handle.
     * @return     Pointer to error string, valid until the next API call.
     *             Returns empty string if no error.
     */
    AC_API const char *ac_get_last_error(AcHandle ctx);

    /* ═══════════════════════════ Local DB Queries ════════════════════════════ */

    /**
     * @brief Get study items for a game session (deterministic order).
     *
     * Items are sorted by anki_note_id ASC, then shuffled with Fisher-Yates
     * using the provided seed. Returns a heap-allocated array.
     *
     * @param ctx       Valid handle.
     * @param config    Session configuration (seed, limit, filters).
     * @param out_count Output: number of items returned.
     * @return          Heap-allocated array of AcStudyItem. Caller must free
     *                  via ac_free_items(). Returns NULL if no items.
     */
    AC_API AcStudyItem *ac_get_session_items(AcHandle ctx, const AcSessionConfig *config, int32_t *out_count);

    /**
     * @brief Get total count of imported study items.
     *
     * @param ctx         Valid handle.
     * @param deck_filter Filter by deck name (NULL = all decks).
     * @return            Count of matching items.
     */
    AC_API int32_t ac_get_item_count(AcHandle ctx, const char *deck_filter);

    /**
     * @brief Whether a word is in the learner's flashcards, in any deck.
     *
     * Local only - never contacts Anki. True for a note this library
     * exported and Anki accepted (or already had), and for one imported
     * from Anki; false for a pending or failed export.
     *
     * @param ctx     Valid handle.
     * @param surface The word as written on the note (UTF-8).
     * @return        1 if present, 0 otherwise.
     */
    AC_API int32_t ac_has_note_for(AcHandle ctx, const char *surface);

    /**
     * @brief Get a single study item by local DB ID.
     *
     * @param ctx      Valid handle.
     * @param local_id Local database row ID.
     * @return         Heap-allocated item. Caller must free via ac_free_item().
     *                 Returns NULL if not found.
     */
    AC_API AcStudyItem *ac_get_item(AcHandle ctx, int64_t local_id);

    /* ═══════════════════════════ Memory ═════════════════════════════════════ */

    /**
     * @brief Free an array of study items returned by ac_get_session_items().
     *
     * @param items  Pointer to array (may be NULL).
     * @param count  Number of items in the array.
     */
    AC_API void ac_free_items(AcStudyItem *items, int32_t count);

    /**
     * @brief Free a single study item returned by ac_get_item().
     *
     * @param item  Pointer to item (may be NULL).
     */
    AC_API void ac_free_item(AcStudyItem *item);

#ifdef __cplusplus
}
#endif

#endif /* ANKICONNECT_API_H */
