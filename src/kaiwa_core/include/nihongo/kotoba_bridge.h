/**
 * @file kotoba_bridge.h
 * @brief The C ABI the mobile shells speak to the game engine (#370).
 *
 * Android and Apple get native user interfaces over the same C++ engine.
 * The seam between them is deliberately narrow: not per-method JNI over
 * ~80 KotobaBattle getters (hundreds of hand-written stubs, and Swift
 * would need its own set), but a snapshot/command pair.
 *
 *   - kb_command() takes one JSON action ("start this mode", "choose 2")
 *   - kb_snapshot() returns the entire visible state as JSON
 *
 * That shape is not a compromise, it is what the target frameworks
 * already are. Compose and SwiftUI re-render from state; one snapshot per
 * transition IS their model, where the ImGui view's per-frame getter
 * polling is not. Six functions are legible enough to hand-write for JNI
 * and import directly into Swift with no wrapper at all.
 *
 * C11, no C++ types across the boundary, no ownership handed to the
 * caller: returned strings live in per-call thread-local storage inside
 * the library and stay valid until that thread's next bridge call. Copy
 * them before calling again.
 *
 * THREADING: kb_command() blocks — it opens databases, tokenizes and
 * samples. Call it off the UI thread (Dispatchers.IO, a Swift Task) and
 * read the snapshot afterwards. One command at a time; the library does
 * not serialize concurrent callers for you.
 */

#ifndef KAIWA_KOTOBA_BRIDGE_H
#define KAIWA_KOTOBA_BRIDGE_H

#ifdef _WIN32
#ifdef KAIWA_CORE_BUILD
#define KB_BRIDGE_API __declspec(dllexport)
#else
#define KB_BRIDGE_API __declspec(dllimport)
#endif
#else
#define KB_BRIDGE_API __attribute__((visibility("default")))
#endif

#ifdef __cplusplus
extern "C"
{
#endif

    /** Status codes. Anything non-zero leaves kb_last_error() set. */
    typedef enum KbStatus
    {
        KB_OK = 0,
        KB_ERR_NOT_INITIALIZED = 1,
        KB_ERR_BAD_ARGUMENT = 2,  /**< malformed JSON, or an unknown command */
        KB_ERR_NO_CORPUS = 3,     /**< the corpus file is missing or unreadable */
        KB_ERR_REFUSED = 4        /**< a valid command the engine could not honour */
    } KbStatus;

    /**
     * @brief Start the engine against a downloaded corpus.
     *
     * @param data_dir   Writable directory the app owns; the player's
     *                   database (progress, lookup history) is created here.
     * @param corpus_path The game corpus, as produced by
     *                   `kaiwa_cli --make-game-corpus`. Nothing on the
     *                   device ever compiles dictionaries.
     * Idempotent: calling it again with the same paths is a no-op.
     */
    KB_BRIDGE_API int kb_init(const char *data_dir, const char *corpus_path);

    /** Release the engine. Safe to call without kb_init(). */
    KB_BRIDGE_API void kb_shutdown(void);

    /**
     * @brief Perform one action, given as a JSON object.
     *
     * Recognized commands:
     *   {"cmd":"startRound","mode":"Cloze"}   — mode names as in GameMode
     *   {"cmd":"submitChoice","index":2}      — the one-click modes
     *   {"cmd":"submitGuess","guess":"たべる"} — Classic / MeaningClue
     *   {"cmd":"skipRound"} / {"cmd":"nextRound"} / {"cmd":"returnToMenu"}
     *   {"cmd":"setFilter","source":"Dictionary","jlpt":"N5"}
     *
     * Blocking. Returns KB_OK or a KbStatus; the resulting state is read
     * with kb_snapshot().
     */
    KB_BRIDGE_API int kb_command(const char *json);

    /**
     * @brief The whole visible state as a JSON object.
     *
     * Always includes "state", "mode" and "error"; a live round adds the
     * fields that round needs (prompt, choices, sentence, translation,
     * blanked, tiles...), and "profile" carries level, XP and streaks. The
     * view renders from this and nothing else.
     *
     * @return A JSON string owned by the library, valid until this
     *         thread's next bridge call. Never NULL.
     */
    KB_BRIDGE_API const char *kb_snapshot(void);

    /** Human-readable text for the last failure ("" when none). Same
     *  lifetime rule as kb_snapshot(). */
    KB_BRIDGE_API const char *kb_last_error(void);

#ifdef __cplusplus
} // extern "C"
#endif

#endif // KAIWA_KOTOBA_BRIDGE_H
