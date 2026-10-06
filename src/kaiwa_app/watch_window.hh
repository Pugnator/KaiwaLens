/**
 * @file watch_window.hh
 * @brief The thread that reads the screen, for Watch and for a capture.
 *
 * A grab is a BitBlt on Windows, but on a portal desktop the first one waits
 * for the learner to answer the sharing dialog - up to two minutes - and the
 * UI thread may wait for nothing (owner, 2026-10-06). It has a thread of its
 * own rather than a lane of ui_tasks.hh: Watch reads every 400 ms and must
 * not queue behind a card's queries on the Local lane, and a dialog left
 * open must not hold up every other press while it is.
 *
 * What a read finds goes back through KaiwaUI::Tasks::post(), as any
 * background answer does. Kaiwa::Platform::ScreenCapture is safe off the
 * main thread on every system (its own connection, under its own lock).
 */
#pragma once

#include <functional>

namespace KaiwaUI::ScreenReads
{
/// Run @p read on the screen-reading thread, after the reads asked before.
/// Ignored once shutdown() has begun.
void run(std::function<void()> read);

/// Drop the reads still waiting, finish the one under way, join the thread.
/// At the exit, beside KaiwaUI::Tasks::shutdown() and while the platform
/// it reads through is still up.
void shutdown();
} // namespace KaiwaUI::ScreenReads
