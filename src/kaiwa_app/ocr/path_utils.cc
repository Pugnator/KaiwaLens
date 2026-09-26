/// @file path_utils.cc
/// @brief UTF-8 aware filesystem path construction.
///
/// Plain C++ now (spec 026 T025): the wide conversion is text_utf.hpp's.

#include "path_utils.hpp"

#include "text_utf.hpp"

namespace Kaiwa::OCR
{

std::filesystem::path pathFromUtf8(const std::string &utf8)
{
    // Where paths are wide (Windows), through UTF-16: a narrow std::string
    // is read in the ANSI code page there, which loses any character
    // outside it - a Japanese user name, say. Elsewhere paths are UTF-8.
    if constexpr (sizeof(wchar_t) == 2)
    {
        return std::filesystem::path(KaiwaText::widen(utf8));
    }
    else
    {
        return std::filesystem::path(utf8);
    }
}

} // namespace Kaiwa::OCR
