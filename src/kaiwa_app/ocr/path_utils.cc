/// @file path_utils.cc
/// @brief UTF-8 aware filesystem path construction.
///
/// The Win32 conversion lives in a translation unit of its own so that
/// <windows.h> (and its min/max macros) stays out of the OCR headers.

#include "path_utils.hpp"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace Kaiwa::OCR
{

    std::filesystem::path pathFromUtf8(const std::string &utf8)
    {
#ifdef _WIN32
        if (utf8.empty())
        {
            return {};
        }

        const int wideLength = MultiByteToWideChar(
            CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()), nullptr, 0);
        if (wideLength <= 0)
        {
            // Not valid UTF-8 — fall back to the caller's bytes rather than
            // silently producing an empty path.
            return std::filesystem::path(utf8);
        }

        std::wstring wide(static_cast<std::size_t>(wideLength), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, utf8.c_str(), static_cast<int>(utf8.size()),
                            wide.data(), wideLength);
        return std::filesystem::path(wide);
#else
        return std::filesystem::path(utf8);
#endif
    }

} // namespace Kaiwa::OCR
