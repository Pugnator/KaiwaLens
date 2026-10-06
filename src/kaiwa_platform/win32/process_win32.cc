/// @file process_win32.cc
/// @brief Starting programs on Windows: CreateProcess, moved from
/// kaiwa_app's update_window.cc (restart), app_update_window.cc (the
/// installer), tray.cc (the game) and kotoba_app's main.cc (its installer)
/// (spec 026 T024).

#include "kaiwa/platform/process.hh"
#include "win32_internal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <shellapi.h>

#include <filesystem>

namespace Kaiwa::Platform::Process
{

namespace
{
std::string g_lastError;

bool start(const std::string &path, const std::vector<std::string> &args, const std::string &workingDir)
{
    std::string cmd = "\"" + path + "\"";
    for (const auto &arg : args)
    {
        cmd += ' ';
        cmd += arg;
    }
    std::wstring wide = Win32::widen(cmd);
    const std::wstring dir = Win32::widen(workingDir);
    STARTUPINFOW si = {};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi = {};
    if (!CreateProcessW(nullptr, wide.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.empty() ? nullptr : dir.c_str(),
                        &si, &pi))
    {
        g_lastError = std::to_string(GetLastError());
        LOG_INFO("Process: could not start {} (error {})\n", cmd, g_lastError);
        return false;
    }
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    g_lastError.clear();
    return true;
}
} // namespace

std::string selfPath()
{
    std::wstring buffer(MAX_PATH, L'\0');
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
        {
            return {};
        }
        if (length < buffer.size())
        {
            buffer.resize(length);
            return Win32::narrow(buffer);
        }
        buffer.resize(buffer.size() * 2); // a path longer than MAX_PATH
    }
}

bool launch(const std::string &path, const std::vector<std::string> &args)
{
    return start(path, args, {});
}

bool relaunchSelf(const std::vector<std::string> &args)
{
    const std::string self = selfPath();
    if (self.empty())
    {
        g_lastError = std::to_string(GetLastError());
        return false;
    }
    // In wide characters throughout: path::string() is the ANSI code page on
    // MinGW, which would lose a folder name outside it.
    return start(self, args, Win32::narrow(std::filesystem::path(Win32::widen(self)).parent_path().wstring()));
}

bool openFolder(const std::string &folder)
{
    const std::wstring wide = Win32::widen(folder);
    // ShellExecute's old contract: a value above 32 is success.
    const auto result =
        reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
    if (result <= 32)
    {
        g_lastError = std::to_string(result);
        LOG_INFO("Process: could not open {} (error {})\n", folder, g_lastError);
        return false;
    }
    g_lastError.clear();
    return true;
}

std::string lastError()
{
    return g_lastError;
}

void exitNow(int32_t code)
{
    ExitProcess(static_cast<UINT>(code));
}

} // namespace Kaiwa::Platform::Process
