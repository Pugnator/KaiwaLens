/**
 * @file kaiwa_runtime.hpp
 * @brief Explicit library initialization and shutdown (#366).
 *
 * Loading kaiwa_core used to have side effects: DllMain (and the ELF
 * constructor on Linux) parsed config.yml and configured logging during
 * attach — file I/O and YAML parsing while Windows holds the loader lock,
 * which is the classic recipe for deadlocks that reproduce on one machine
 * in ten. A host that wanted to parameterize initialization (a mobile
 * shell passing its own data directory, a test harness wanting silence)
 * had no seam to do it through.
 *
 * Now the host decides. Call kaiwaCoreInit() first thing in main();
 * loading the library does nothing observable.
 */

#pragma once

#include "kaiwa_api.hpp"

/**
 * @brief Initialize the library: logging destination and level from the
 *        settings, metrics-dump-at-exit registration.
 *
 * Idempotent — a second call is a no-op, so shells that also configure
 * logging themselves keep working unchanged. Registers
 * kaiwaCoreShutdown() via atexit as a safety net; hosts that skip normal
 * exit (std::_Exit) should call it explicitly.
 */
KAIWA_API void kaiwaCoreInit();

/**
 * @brief Flush what the library owes the disk (the metrics report).
 *        Idempotent; safe to call before atexit fires it again.
 */
KAIWA_API void kaiwaCoreShutdown();
