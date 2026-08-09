#ifdef _WIN32
#include <Windows.h>
#include "logger/log.hpp"
#include "settings/manager.hpp"
#include "metrics/profiler.hpp"

BOOL APIENTRY DllMain(HMODULE hModule, DWORD reason, LPVOID lpReserved)
{
    switch (reason)
    {
    case DLL_PROCESS_ATTACH:
    {
        // Initialization code for when the DLL is loaded
        constexpr RotationConfig logRotation{.max_file_size = 5 * 1024 * 1024, .max_backup_count = 5, .compress = true};
        switch (int traceType = Settings::SettingsManager::get().getLoggingTypeSettings(); traceType)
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
        int log = Settings::SettingsManager::get().getLoggingLevelSettings();
        switch (log)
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
    break;
    case DLL_PROCESS_DETACH:
        Profiler::getInstance().dumpTextReport("metrics.txt");
        // Cleanup code for when the DLL is unloaded
        break;
    case DLL_THREAD_ATTACH:
        // Thread-specific initialization code
        break;
    case DLL_THREAD_DETACH:
        // Thread-specific cleanup code
        break;
    default:
        break;
    }
    return TRUE;
}
#endif