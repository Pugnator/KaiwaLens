/**
 * @file kaiwa_runtime.cc
 * @brief What DllMain and the ELF constructor used to do, made explicit (#366).
 */

#include "kaiwa_runtime.hpp"
#include "logger/log.hpp"
#include "metrics/profiler.hpp"
#include "settings/manager.hpp"

#include <atomic>
#include <cstdlib>

namespace
{
std::atomic<bool> initDone{false};
std::atomic<bool> shutdownDone{false};
} // namespace

void kaiwaCoreShutdown()
{
    if (shutdownDone.exchange(true))
    {
        return;
    }
    Profiler::getInstance().dumpTextReport("metrics.txt");
}

void kaiwaCoreInit()
{
    if (initDone.exchange(true))
    {
        return;
    }

    // Ported verbatim from the old DllMain attach path: destination and
    // level from the settings, rotation for the file sink.
    constexpr RotationConfig logRotation{.max_file_size = 5 * 1024 * 1024, .max_backup_count = 5, .compress = true};
    switch (Settings::SettingsManager::get().getLoggingTypeSettings())
    {
    case 0:
        Log::get().configure(TraceType::console);
        break;
    case 1:
        Log::get().configure(TraceType::file, "log.txt", logRotation);
        break;
    default:
        break;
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

    // Safety net for hosts that exit normally; hosts that hard-exit
    // (std::_Exit) call kaiwaCoreShutdown() themselves.
    std::atexit(kaiwaCoreShutdown);
}
