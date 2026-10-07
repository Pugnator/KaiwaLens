/**
 * @file ac_types.h
 * @brief Public C types for the AnkiConnect integration library.
 *
 * This header defines error codes, status enums, structs, and callback typedefs
 * used by the AnkiConnect integration library. All strings are UTF-8
 * null-terminated. Include this header before ankiconnect_api.h.
 */

#ifndef AC_TYPES_H
#define AC_TYPES_H

#include <stdint.h>

/* This header is real C11, not just extern-"C"-wrapped C++ — the enums
 * below are deliberately unscoped for that reason (they used to be
 * `enum class`, which C rejects). tests/c/ac_contract.c compiles it as
 * C11 so the claim cannot silently rot again (#366). All enums fit in an
 * int on every supported ABI. */

#ifdef __cplusplus
extern "C"
{
#endif

    /* ──────────────────────────── Opaque Handle ──────────────────────────── */

    /** Opaque handle to an AnkiConnect context. */
    typedef struct AcContext *AcHandle;

    /* ──────────────────────────── Error Codes ─────────────────────────────── */

    /**
     * @brief Error codes returned by AnkiConnect API functions.
     */
    typedef enum AcErrorCode
    {
        AC_OK = 0,              /**< Success */
        AC_ERR_CONNECTION = 1,  /**< Cannot reach AnkiConnect */
        AC_ERR_TIMEOUT = 2,     /**< Request timed out */
        AC_ERR_PROTOCOL = 3,    /**< Invalid response from AnkiConnect */
        AC_ERR_DUPLICATE = 4,   /**< Note already exists (not a real error) */
        AC_ERR_INVALID_ARG = 5, /**< Bad argument passed to API */
        AC_ERR_BUSY = 6,        /**< Operation already in progress */
        AC_ERR_CANCELLED = 7,   /**< Operation was cancelled */
        AC_ERR_DB = 8,          /**< SQLite error */
        AC_ERR_ANKI = 9,        /**< AnkiConnect returned an error string */
        AC_ERR_VERSION = 10,    /**< AnkiConnect version too old */
        AC_ERR_UNKNOWN = 99     /**< Unknown error */
    } AcErrorCode;

    /* ──────────────────────────── Connection Status ──────────────────────── */

    /**
     * @brief Connection status indicators.
     */
    typedef enum AcStatus
    {
        AC_STATUS_UNKNOWN = 0,         /**< Not yet checked */
        AC_STATUS_CONNECTED = 1,       /**< AnkiConnect reachable and version OK */
        AC_STATUS_DISCONNECTED = 2,    /**< Cannot reach AnkiConnect */
        AC_STATUS_VERSION_MISMATCH = 3 /**< AnkiConnect version too old */
    } AcStatus;

    /* ──────────────────────────── Log Levels ──────────────────────────────── */

    /**
     * @brief Log severity levels for the log callback.
     */
    typedef enum AcLogLevel
    {
        AC_LOG_ERROR = 0, /**< Errors only */
        AC_LOG_WARN = 1,  /**< + warnings */
        AC_LOG_INFO = 2,  /**< + operational info */
        AC_LOG_DEBUG = 3  /**< + HTTP bodies, SQL statements */
    } AcLogLevel;

    /* ──────────────────────────── Structs ─────────────────────────────────── */

    /**
     * @brief A vocabulary study item imported from Anki or stored locally.
     *
     * String fields are owned by the library and remain valid until freed via
     * ac_free_items() or ac_free_item(). Any field may be NULL except `surface`.
     */
    typedef struct
    {
        char *surface;         /**< Expression (required, non-NULL) */
        char *reading;         /**< Reading (may be NULL) */
        char *meaning;         /**< Meaning (may be NULL) */
        char *example_ja;      /**< Example JP sentence (may be NULL) */
        char *example_en;      /**< Example EN sentence (may be NULL) */
        char *parts_of_speech; /**< POS tags (may be NULL) */
        char *tags;            /**< Space-separated tags (may be NULL) */
        char *jlpt_level;      /**< "N1"–"N5" or NULL */
        char *deck;            /**< Deck name (may be NULL) */
        char *model;           /**< Model name (may be NULL) */
        int64_t anki_note_id;  /**< Anki note ID (0 if not from Anki) */
        int64_t local_id;      /**< Local DB row ID (0 if not persisted) */
    } AcStudyItem;

    /**
     * @brief Fields for creating a new note in Anki.
     *
     * All string pointers must remain valid for the duration of the API call.
     * NULL pointers are treated as empty strings. `surface` is required.
     */
    typedef struct
    {
        const char *deck;       /**< Target deck (NULL → configured default) */
        const char *model;      /**< Note type (NULL → configured default) */
        const char *surface;    /**< Expression (required) */
        const char *reading;    /**< Reading (may be NULL) */
        const char *meaning;    /**< Meaning (may be NULL) */
        const char *example_ja; /**< Example JP (may be NULL) */
        const char *example_en; /**< Example EN (may be NULL) */
        const char *tags;       /**< Space-separated tags (may be NULL) */
        /* Added for the KaiwaLens note type; last, so a zero-initialised
           struct from an older caller leaves them NULL. */
        const char *furigana;       /**< Anki furigana syntax, 降[ふ]る (may be NULL) */
        const char *level;          /**< JLPT level, "N4" (may be NULL) */
        const char *part_of_speech; /**< Word class, "Noun" (may be NULL) */
    } AcNoteFields;

    /**
     * @brief Configuration for a study session query.
     */
    typedef struct
    {
        uint32_t seed;           /**< RNG seed for shuffle (0 = use current time) */
        int32_t limit;           /**< Max items to return (0 = no limit) */
        const char *deck_filter; /**< Filter by deck name (NULL = all) */
        const char *tag_filter;  /**< Filter by tag prefix (NULL = all) */
    } AcSessionConfig;

    /**
     * @brief Result of an async operation.
     *
     * The `error_message` pointer is valid until the next API call on the
     * same context. Do not free it.
     */
    typedef struct
    {
        AcErrorCode error_code;    /**< Result error code */
        int32_t count;             /**< Items affected */
        int64_t note_id;           /**< Anki note ID (for addNote result) */
        const char *error_message; /**< Detailed error (valid until next call) */
    } AcResult;

    /* ──────────────────────────── Callbacks ───────────────────────────────── */

    /**
     * @brief Progress callback invoked on the worker thread.
     *
     * @param percent   Completion percentage 0–100.
     * @param stage     Current stage name (e.g. "fetch", "store", "done").
     * @param message   Human-readable progress message.
     * @param user_data Opaque pointer provided during callback registration.
     *
     * @note Called on the worker thread. The host must handle thread safety.
     */
    typedef void (*AcProgressCallback)(int32_t percent, const char *stage, const char *message, void *user_data);

    /**
     * @brief Log callback invoked on the worker thread.
     *
     * @param level     Log severity (AcLogLevel).
     * @param message   UTF-8 log message.
     * @param user_data Opaque pointer provided during callback registration.
     *
     * @note Called on the worker thread. The host must handle thread safety.
     *       If no callback is set, the library produces no output.
     */
    typedef void (*AcLogCallback)(int32_t level, const char *message, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* AC_TYPES_H */
