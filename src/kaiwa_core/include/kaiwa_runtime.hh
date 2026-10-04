/**
 * @file kaiwa_runtime.hh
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

#include "kaiwa_api.hh"

#include <string>

/**
 * @brief What a host can tell the library about its own storage (#370).
 *
 * Every field is optional; an empty string keeps the desktop's derived
 * behaviour. A mobile shell fills all three, because on Android nothing
 * about the install layout is guessable from inside a library.
 */
struct KaiwaCoreConfig
{
    std::string configPath;  ///< Settings file to load instead of the default.
    std::string corpusPath;  ///< The dictionary database file.
    std::string userDataDir; ///< Where userdict.db3 lives (created if needed).
    // Spec 026 R12: a Linux package's places (Settings::PathOverrides).
    std::string appDir;       ///< getAppDir(): dict_dir's base, the shells' own files
    std::string resourcesDir; ///< read-only files shipped with the program
    std::string modelsDir;    ///< the OCR models folder
    std::string stateDir;     ///< log.txt and metrics.* (created if needed)
    /// Log to this file of the state folder instead of where the settings
    /// say, from the first line: a host whose standard output carries its
    /// answers (kaiwa_cli's verbs, spec 038). Empty: the settings decide.
    std::string logFileName;
};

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
 * @brief Initialize with host-supplied paths.
 *
 * Applies @p config (settings file, corpus, user data directory) BEFORE
 * logging is configured and before anything can open a database, then
 * performs the same initialization as kaiwaCoreInit(). Idempotent in the
 * same way: the first call wins.
 */
KAIWA_API void kaiwaCoreInit(const KaiwaCoreConfig &config);

/**
 * @brief Flush what the library owes the disk (the metrics report).
 *        Idempotent; safe to call before atexit fires it again.
 */
KAIWA_API void kaiwaCoreShutdown();

/**
 * @brief Write the profiler's report now: metrics.txt and metrics.csv
 *        beside log.txt (or KAIWA_PROFILE as the base name), cumulative
 *        since the process started. Shutdown writes the same report.
 * @return false when nothing was recorded, or the files could not be
 *         written.
 */
KAIWA_API bool kaiwaWriteProfile();
