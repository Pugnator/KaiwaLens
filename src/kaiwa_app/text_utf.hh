/// @file text_utf.hh
/// @brief UTF-8 to wide strings and back, in plain C++ (spec 026 T025).
///
/// One place for what popup_text, ui_text and the OCR path helper each did
/// with MultiByteToWideChar on Windows and by hand elsewhere. UTF-16 where
/// wchar_t is 16 bits (Windows), surrogate pairs and all; UTF-32 where it
/// is 32 (Linux). A truncated sequence at the end is dropped rather than
/// read past.
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

namespace KaiwaText
{

inline std::wstring widen(std::string_view utf8)
{
    std::wstring out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();)
    {
        const auto lead = static_cast<uint8_t>(utf8[i]);
        char32_t code = 0;
        std::size_t extra = 0;
        if (lead < 0x80)
        {
            code = lead;
        }
        else if (lead < 0xE0)
        {
            code = lead & 0x1F;
            extra = 1;
        }
        else if (lead < 0xF0)
        {
            code = lead & 0x0F;
            extra = 2;
        }
        else
        {
            code = lead & 0x07;
            extra = 3;
        }
        if (i + extra >= utf8.size())
        {
            break; // truncated sequence: drop the tail rather than read past it
        }
        for (std::size_t k = 1; k <= extra; ++k)
        {
            code = (code << 6) | (static_cast<uint8_t>(utf8[i + k]) & 0x3F);
        }
        if constexpr (sizeof(wchar_t) == 2)
        {
            if (code >= 0x10000)
            {
                code -= 0x10000;
                out.push_back(static_cast<wchar_t>(0xD800 + (code >> 10)));
                out.push_back(static_cast<wchar_t>(0xDC00 + (code & 0x3FF)));
                i += extra + 1;
                continue;
            }
        }
        out.push_back(static_cast<wchar_t>(code));
        i += extra + 1;
    }
    return out;
}

inline std::string narrow(std::wstring_view wide)
{
    std::string out;
    out.reserve(wide.size() * 3);
    for (std::size_t i = 0; i < wide.size(); ++i)
    {
        char32_t code = static_cast<char32_t>(wide[i]);
        if constexpr (sizeof(wchar_t) == 2)
        {
            if (code >= 0xD800 && code <= 0xDBFF && i + 1 < wide.size())
            {
                const auto low = static_cast<char32_t>(wide[i + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                    ++i;
                }
            }
        }
        if (code < 0x80)
        {
            out.push_back(static_cast<char>(code));
        }
        else if (code < 0x800)
        {
            out.push_back(static_cast<char>(0xC0 | (code >> 6)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else if (code < 0x10000)
        {
            out.push_back(static_cast<char>(0xE0 | (code >> 12)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0 | (code >> 18)));
            out.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }
    return out;
}

} // namespace KaiwaText
