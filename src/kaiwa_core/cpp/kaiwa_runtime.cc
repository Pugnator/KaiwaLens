/**
 * @file kaiwa_runtime.cc
 * @brief What DllMain and the ELF constructor used to do, made explicit (#366).
 */

#include "kaiwa_runtime.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"
#include "update/scratch.hh"

#include <atomic>
#include <cstdlib>
#include <filesystem>

namespace
{
std::atomic<bool> initDone{false};
std::atomic<bool> shutdownDone{false};

// Set when shutdown runs from atexit, after main() has returned. By then
// glibc has already destroyed the main thread's thread_local objects - it
// runs those destructors first in exit() - and TinyLog formats every line
// into a thread_local buffer. A line logged here wrote into freed memory:
// the heap was corrupted and the process aborted in its own cleanup about
// one exit in six on Linux (spec 026 T030's CI run). Shells shut down
// explicitly before returning; this path, the safety net, logs nothing.
std::atomic<bool> afterMain{false};

void shutdownAfterMain()
{
    afterMain.store(true);
    kaiwaCoreShutdown();
}

/// KaiwaCoreConfig::logFileName, for kaiwaCoreInit() below.
std::string &logFileOverride()
{
    static std::string name;
    return name;
}
} // namespace

bool kaiwaWriteProfile()
{
    // Where the report goes: KAIWA_PROFILE if set, else metrics.* beside the
    // process, which is where log.txt is. Profiling is on by default since
    // 2026-09-25 (#380), so this is what a run leaves behind.
    if (!Kaiwa::Metrics::enabled())
    {
        return false;
    }
    // NOLINTNEXTLINE(concurrency-mt-unsafe) the program never writes its environment
    const char *target = std::getenv("KAIWA_PROFILE");
    const std::string base =
        (target != nullptr && *target != '\0') ? std::string(target) : Settings::getStatePath("metrics");
    if (!Kaiwa::Metrics::dump(base))
    {
        return false;
    }
    if (afterMain.load())
    {
        return true; // written; not logged (see afterMain)
    }
    LOG_INFO("Profiler: {} site(s) written to {}.txt and {}.csv\n", Kaiwa::Metrics::siteCount(), base, base);
    return true;
}

void kaiwaCoreShutdown()
{
    if (shutdownDone.exchange(true))
    {
        return;
    }
    // This process's download scratch, whatever no Job already removed.
    // A process that never gets here - a crash, a kill - is what the sweep
    // in kaiwaCoreInit is for.
    Scratch::releaseMine();
    // The profiler's report, the same one the tray writes on demand.
    // Silent when the build recorded nothing.
    kaiwaWriteProfile();
    // Last, so everything above is on record. TinyLog 0.2 writes and
    // compresses rotated logs on threads of its own, which static
    // destructors cannot join; a host that hard-exits skips those
    // destructors altogether. Logging after this still works, written
    // synchronously.
    tinylog::shutdown();
}

void kaiwaCoreInit(const KaiwaCoreConfig &config)
{
    // Paths first: logging configuration below already reads the settings,
    // and a host that named a config file means that one. The overrides go
    // in before the settings are first read, so a read-only folder beside
    // the executable is never written to.
    Settings::setPathOverrides(
        {config.configPath, config.appDir, config.resourcesDir, config.modelsDir, config.stateDir});
    for (const std::string &dir : {config.appDir, config.stateDir})
    {
        if (!dir.empty())
        {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
        }
    }
    if (!config.configPath.empty())
    {
        // Create it from the embedded defaults when absent: a host that
        // names a settings file is telling us where its storage is, not
        // asserting that a file is already there. On Android nothing has
        // ever written one, and there is no writable working directory to
        // fall back to.
        Settings::SettingsManager::get().reloadFromFile(config.configPath, true);
    }
    if (!config.userDataDir.empty())
    {
        std::error_code ec;
        std::filesystem::create_directories(config.userDataDir, ec);
    }
    if (!config.corpusPath.empty() || !config.userDataDir.empty())
    {
        Settings::setDatabasePathOverrides(config.corpusPath, config.userDataDir);
    }
    logFileOverride() = config.logFileName;
    kaiwaCoreInit();
}

void kaiwaCoreInit()
{
    if (initDone.exchange(true))
    {
        return;
    }

    // Ported verbatim from the old DllMain attach path: destination and
    // level from the settings, rotation for the file sink.
    //
    // Wrapped, because reading settings can throw and NOTHING here is worth
    // aborting a process over. A host with no settings file — an Android
    // app, where there is also no writable working directory to fall back
    // to — used to die on startup with YAML::InvalidNode escaping this
    // function: a missing `log_type` key killed the app before a single
    // line of the game ran (#370).
    constexpr RotationConfig logRotation{
        .max_file_size = std::size_t{5} * 1024 * 1024, .max_backup_count = 5, .compress = true};
    try
    {
        if (!logFileOverride().empty())
        {
            Log::get().configure(TraceType::file, Settings::getStatePath(logFileOverride()), logRotation);
        }
        else
        {
            switch (Settings::SettingsManager::get().getLoggingTypeSettings())
            {
            case 0:
                Log::get().configure(TraceType::console);
                break;
            case 1:
                Log::get().configure(TraceType::file, Settings::getStatePath("log.txt"), logRotation);
                break;
            default:
                break;
            }
        }
        switch (Settings::SettingsManager::get().getLoggingLevelSettings())
        {
            using enum TraceSeverity;
        case 0:
            Log::get().set_level(info);
            break;
        case 1:
            Log::get().set_level(warning);
            break;
        case 2:
            Log::get().set_level(debug);
            break;
        default:
            Log::get().set_level(info);
            break;
        }
    }
    catch (const std::exception &)
    {
        // Unconfigured logging is a degraded log, not a dead application.
        Log::get().set_level(TraceSeverity::info);
    }

    // What crashed processes left in the download scratch. After logging
    // is configured, so what it removes is on record; before any shell
    // starts a download of its own. See update/scratch.hh.
    try
    {
        Scratch::sweep();
    }
    catch (const std::exception &e)
    {
        // Cleanup is never worth refusing to start over.
        LOG_INFO("Scratch: startup sweep failed: {}\n", e.what());
    }

    // Safety net for hosts that exit normally; hosts that hard-exit
    // (std::_Exit) call kaiwaCoreShutdown() themselves.
    if (std::atexit(shutdownAfterMain) != 0)
    {
        LOG_INFO("Runtime: could not register the exit-time shutdown\n");
    }
}
