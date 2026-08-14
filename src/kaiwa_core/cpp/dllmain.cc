#ifdef _WIN32
#include <Windows.h>

// Deliberately trivial (#366). This used to parse config.yml and configure
// logging on DLL_PROCESS_ATTACH, and dump the metrics report on detach —
// file I/O and YAML parsing while Windows holds the loader lock, which is
// the classic setup for load-time deadlocks, and side effects no embedding
// host can opt out of. That work now lives in kaiwaCoreInit() /
// kaiwaCoreShutdown() (kaiwa_runtime.hpp), called explicitly by each shell.
BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
    return TRUE;
}
#endif
