/// @file process_win32.cc
/// @brief Starting programs on Windows: CreateProcess, moved from
/// kaiwa_app's update_window.cc (restart), app_update_window.cc (the
/// installer), tray.cc (the game) and kotoba_app's main.cc (its installer)
/// (spec 026 T024).

#include "kaiwa/platform/process.hpp"
#include "win32_internal.hpp"

#include "logger/log.hpp"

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

std::string findProgram(const std::string &binary, const std::string &, std::vector<std::string> &looked)
{
    // Beside this executable, as both installers put them.
    const std::filesystem::path dir = std::filesystem::path(Win32::widen(selfPath())).parent_path();
    const std::filesystem::path candidate = dir / Win32::widen(binary + ".exe");
    looked.push_back(Win32::narrow(candidate.wstring()));
    std::error_code ec;
    return std::filesystem::exists(candidate, ec) ? Win32::narrow(candidate.wstring()) : std::string();
}

std::string lastError()
{
    return g_lastError;
}

void exitNow(int code)
{
    ExitProcess(static_cast<UINT>(code));
}

} // namespace Kaiwa::Platform::Process
