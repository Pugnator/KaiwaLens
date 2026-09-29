#pragma once

/**
 * @file self_path.hh
 * @brief The path of the running executable, on every system (spec 028 T007).
 *
 * Linux reads /proc/self/exe, which macOS does not have: two readers in the
 * core took it for granted, so on a Mac the settings found no folder beside
 * the executable and Lua no library to require. One helper instead, where
 * the core already keeps its small per-system pairs.
 */

#include <filesystem>
#include <string>
#include <system_error>
#include <vector>

#if defined(_WIN32)
#include <windows.h> // NOSONAR - MinGW SDK uses lowercase header names
#elif defined(__APPLE__)
#include <mach-o/dyld.h>

#include <cstdint>
#endif

namespace Util
{
/**
 * @brief The running executable's absolute path, symbolic links resolved;
 * empty when the system will not say.
 */
inline std::filesystem::path selfPath()
{
    std::error_code ec;
#if defined(_WIN32)
    std::vector<wchar_t> buffer(MAX_PATH);
    for (;;)
    {
        const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length == 0)
        {
            return {};
        }
        if (length < buffer.size())
        {
            return std::filesystem::path(std::wstring(buffer.data(), length));
        }
        buffer.resize(buffer.size() * 2);
    }
#elif defined(__APPLE__)
    // The first call names the size it needs when the buffer is too small.
    std::uint32_t size = 0;
    _NSGetExecutablePath(nullptr, &size);
    std::string buffer(size, '\0');
    if (_NSGetExecutablePath(buffer.data(), &size) != 0)
    {
        return {};
    }
    buffer.resize(buffer.find('\0'));
    // The path it gives may hold "..", or a link the program was started
    // through; the real file is what the neighbours are found beside.
    auto real = std::filesystem::canonical(buffer, ec);
    return ec ? std::filesystem::path(buffer) : real;
#else
    auto real = std::filesystem::read_symlink("/proc/self/exe", ec);
    return ec ? std::filesystem::path() : real;
#endif
}
} // namespace Util
