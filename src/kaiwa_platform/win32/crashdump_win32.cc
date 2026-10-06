/// @file crashdump_win32.cc
/// @brief A minidump written by the program when it crashes (spec 027 T016,
/// research R4): SetUnhandledExceptionFilter and MiniDumpWriteDump, into
/// the CrashDumps folder.

#include "kaiwa/platform/crashdump.hh"
#include "win32_internal.hh"

// Its own block: dbghelp.h needs windows.h (win32_internal.hh) first.
#include <cstdint>
#include <dbghelp.h>

#include <cstdlib>
#include <cwchar>
#include <string>

namespace Kaiwa::Platform::CrashDump
{

namespace
{
// Made at install() so the filter, which runs in a crashed process, does
// no heap work: it formats the file name on its own stack.
std::wstring g_prefix; // <folder>\<app>-<version>-

LONG WINAPI writeDump(EXCEPTION_POINTERS *exception)
{
    SYSTEMTIME now;
    GetLocalTime(&now);
    wchar_t path[1024];
    const int32_t length =
        std::swprintf(path, sizeof(path) / sizeof(path[0]), L"%ls%04u%02u%02u-%02u%02u%02u.dmp", g_prefix.c_str(),
                      now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    if (length > 0)
    {
        const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            MINIDUMP_EXCEPTION_INFORMATION info{GetCurrentThreadId(), exception, FALSE};
            const auto type =
                static_cast<MINIDUMP_TYPE>(MiniDumpWithDataSegs | MiniDumpWithThreadInfo | MiniDumpWithUnloadedModules);
            // No exception record for a dump written on request (writeNow).
            (void)MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, type,
                                    exception != nullptr ? &info : nullptr, nullptr, nullptr);
            CloseHandle(file);
        }
    }
    // Windows' own handling follows: the crash is not hidden.
    return EXCEPTION_CONTINUE_SEARCH;
}
} // namespace

void install(const std::filesystem::path &folder, const std::string &appId, const std::string &version)
{
    prune(folder, appId, kKept);
    g_prefix = (folder / Win32::widen(appId + "-" + version + "-")).wstring();
    SetUnhandledExceptionFilter(writeDump);
}

void writeNow()
{
    if (!g_prefix.empty())
    {
        (void)writeDump(nullptr);
    }
}

void crashNow()
{
    RaiseException(EXCEPTION_ACCESS_VIOLATION, EXCEPTION_NONCONTINUABLE, 0, nullptr);
    std::abort(); // not reached
}

} // namespace Kaiwa::Platform::CrashDump
