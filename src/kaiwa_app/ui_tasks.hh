#pragma once
/**
 * @file ui_tasks.hh
 * @brief Work the UI thread hands off, and the answers it takes back.
 *
 * The UI thread draws and does nothing else: no query, no Lua, no file, no
 * system call, no wait on a lock a worker holds (owner, 2026-10-06). What a
 * press or a new word needs is run() here, on a background thread, in the
 * order asked; what it found comes back through post() and is applied by
 * drain() at the top of a frame, on the UI thread, so the state the windows
 * draw from is only ever touched there.
 *
 * @code
 *   KaiwaUI::Tasks::run([word] {
 *       const bool saved = KaiwaUI::Flashcards::isSaved(word);  // a file, a query
 *       KaiwaUI::Tasks::post([word, saved] { if (s_for == word) s_saved = saved; });
 *   });
 * @endcode
 *
 * An answer can arrive after the window moved on: post() closures check
 * that what they answer is still what is shown.
 */

#include <functional>

namespace KaiwaUI::Tasks
{
/// Which thread runs the work. Each lane runs its work in the order asked;
/// the two lanes run beside each other, so a slow network call never holds
/// up a query the card is waiting for.
enum class Lane
{
    Local,   ///< Disk, the corpus, Lua, the system: quick, but not frame-quick.
    Network, ///< Anything that can wait on another program or a server.
};

/// Run @p work on @p lane's thread, after the work asked of it before.
/// Ignored once shutdown() has begun.
void run(std::function<void()> work, Lane lane = Lane::Local);

/// Run @p apply on the UI thread, at its next drain().
void post(std::function<void()> apply);

/// The UI thread's half: apply what was posted. Once per frame, before
/// anything is drawn.
void drain();

/// Save the settings file, on the Local lane: a write, after a press.
void saveSettings();

/// Finish the work already asked for - a settings save must not be lost to
/// a quit - then join both threads. Before the dictionaries and the library
/// close.
void shutdown();
} // namespace KaiwaUI::Tasks
