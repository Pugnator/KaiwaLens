/**
 * @file child_helper.cc
 * @brief The program tst_child_win32.cc starts (spec 065, W1): what /bin/cat,
 * /bin/sh -c "exit N" and /bin/sleep are to tst_child.cc, for Windows, which
 * has none of them in a form that passes bytes unchanged.
 *
 *   child_helper              copy standard input to standard output, bytes as they are
 *   child_helper exit <n>     end with status n
 *   child_helper sleep <s>    wait s seconds
 *   child_helper args <a>...  print each argument on a line of its own, in UTF-8
 */

#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fcntl.h>
#include <io.h>
#include <string>
#include <windows.h>

namespace
{
std::string utf8(const wchar_t *wide)
{
    const int32_t n = WideCharToMultiByte(CP_UTF8, 0, wide, -1, nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n - 1 : 0), '\0');
    if (n > 1)
    {
        WideCharToMultiByte(CP_UTF8, 0, wide, -1, out.data(), n, nullptr, nullptr);
    }
    return out;
}
} // namespace

int wmain(int argc, wchar_t **argv)
{
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
    const std::wstring mode = argc > 1 ? argv[1] : L"";
    if (mode == L"exit" && argc > 2)
    {
        return _wtoi(argv[2]);
    }
    if (mode == L"sleep" && argc > 2)
    {
        Sleep(static_cast<DWORD>(_wtoi(argv[2])) * 1000);
        return 0;
    }
    if (mode == L"args")
    {
        for (int32_t i = 2; i < argc; ++i)
        {
            const std::string line = utf8(argv[i]) + "\n";
            std::fwrite(line.data(), 1, line.size(), stdout);
        }
        return 0;
    }
    // ReadFile, not fread: fread waits for a whole block, and a short line
    // sent would never come back. ReadFile returns what the pipe has, as cat
    // does.
    const HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    const HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE);
    char block[4096];
    DWORD got = 0;
    while (ReadFile(in, block, sizeof(block), &got, nullptr) && got > 0)
    {
        DWORD wrote = 0;
        for (DWORD at = 0; at < got; at += wrote)
        {
            if (!WriteFile(out, block + at, got - at, &wrote, nullptr))
            {
                return 1;
            }
        }
    }
    return 0;
}
