/// @file text_win32.cc
/// @brief UTF-8 to UTF-16 and back, for every Windows implementation - in
/// the platform's core library, which the tests link too (spec 026).

#include "win32_internal.hh"
#include <cstdint>

namespace Kaiwa::Platform::Win32
{

std::wstring widen(std::string_view utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    const int32_t n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int32_t>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0)
    {
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int32_t>(utf8.size()), out.data(), n);
    }
    return out;
}

std::string narrow(std::wstring_view wide)
{
    if (wide.empty())
    {
        return {};
    }
    const int32_t n =
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int32_t>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0)
    {
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int32_t>(wide.size()), out.data(), n, nullptr,
                            nullptr);
    }
    return out;
}

} // namespace Kaiwa::Platform::Win32
