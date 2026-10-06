/// @file instance_win32.cc
/// @brief One running copy on Windows: the named mutex both applications
/// held in main(), moved from kaiwa_app's and kotoba_app's main.cc (spec
/// 026 T023).
///
/// The mutex is also the installers' handshake: kaiwa.iss and kotoba.iss
/// wait for "<appId>Running" to disappear before touching files. The OS
/// frees it at process death - no PID plumbing, no orphaned lock - so it
/// is held, deliberately, for exactly as long as the process lives.
///
/// An all-users install (spec 027 T025) is run by several accounts, each in
/// its own session, where "<appId>Running" is a different object. Each copy
/// then also holds "Global\<appId>Running", which every session sees, so
/// an update waits for a copy running in another account instead of
/// replacing its files under it. It stops nobody from starting: each account
/// runs its own copy, with its own data.

#include "kaiwa/platform/install.hh"
#include "kaiwa/platform/instance.hh"
#include "logger/log.hpp"
#include "win32_internal.hh"

#include <cstdint>
#include <sddl.h>

namespace Kaiwa::Platform::Instance
{

namespace
{
int32_t g_waitedMs = 0;

/// Hold "Global\<appId>Running" for the life of the process. Every account
/// may open it (a copy in another account's session holds the same one),
/// so it lasts while any copy anywhere runs.
void holdGlobal(const std::string &appId)
{
    PSECURITY_DESCRIPTOR everyone = nullptr;
    if (ConvertStringSecurityDescriptorToSecurityDescriptorW(L"D:(A;;GA;;;WD)", SDDL_REVISION_1, &everyone, nullptr) ==
        FALSE)
    {
        LOG_INFO("Instance: no security descriptor for the global lock (error {})\n", GetLastError());
        return;
    }
    SECURITY_ATTRIBUTES attributes{sizeof(attributes), everyone, FALSE};
    const std::wstring name = L"Global\\" + Win32::widen(appId) + L"Running";
    // Never closed: the handle is the lock, released when the process ends.
    if (CreateMutexW(&attributes, FALSE, name.c_str()) == nullptr)
    {
        LOG_INFO("Instance: the global lock was not taken (error {})\n", GetLastError());
    }
    LocalFree(everyone);
}
} // namespace

bool acquire(const std::string &appId, int32_t waitForPredecessorMs)
{
    const std::string name = appId + "Running";
    HANDLE running = CreateMutexA(nullptr, FALSE, name.c_str());
    // Read at once, before any other call can replace the error code.
    bool alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;
    // A restart finds its predecessor still exiting. The mutex lives while
    // any handle to it is open - ours included - so each look closes ours
    // first.
    g_waitedMs = 0;
    while (alreadyRunning && g_waitedMs < waitForPredecessorMs)
    {
        CloseHandle(running);
        Sleep(100);
        g_waitedMs += 100;
        running = CreateMutexA(nullptr, FALSE, name.c_str());
        alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;
    }
    if (!alreadyRunning && Install::mode() == Install::Mode::AllUsers)
    {
        holdGlobal(appId);
    }
    return !alreadyRunning;
}

int32_t waitedMs()
{
    return g_waitedMs;
}

std::string send(const std::string &, const std::string &, int32_t)
{
    // No command channel on Windows yet (contracts/command-channel.md: added
    // only if the owner wants `--capture` here).
    return {};
}

void listen()
{
}

void release()
{
    // Held until the process ends, for the installers (see the file comment).
}

} // namespace Kaiwa::Platform::Instance
