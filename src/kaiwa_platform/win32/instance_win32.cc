/// @file instance_win32.cc
/// @brief One running copy on Windows: the named mutex both applications
/// held in main(), moved from kaiwa_app's and kotoba_app's main.cc (spec
/// 026 T023).
///
/// The mutex is also the installers' handshake: kaiwa.iss and kotoba.iss
/// wait for "<appId>Running" to disappear before touching files. The OS
/// frees it at process death - no PID plumbing, no orphaned lock - so it
/// is held, deliberately, for exactly as long as the process lives.

#include "kaiwa/platform/instance.hpp"
#include "win32_internal.hpp"

namespace Kaiwa::Platform::Instance
{

namespace
{
int g_waitedMs = 0;
}

bool acquire(const std::string &appId, int waitForPredecessorMs)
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
    return !alreadyRunning;
}

int waitedMs()
{
    return g_waitedMs;
}

std::string send(const std::string &, const std::string &, int)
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
