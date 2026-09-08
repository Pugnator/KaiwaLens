#pragma once
#include "kaiwa_api.hpp"

#include <climits>
#include <cstdint>
#include <string>
#include <string_view>
#include <type_traits>

#define _U32(X) UnicodeConvert::toUTF32(X)
#define _U16(X) UnicodeConvert::toUTF16(X)
#define _U8(X) UnicodeConvert::toUTF8(X)

namespace UnicodeConvert
{
std::string unicodeLiteral(const char32_t literal);
std::string map2utf8(const uint32_t val);

namespace detail
{
KAIWA_API std::string utf32ToUtf8(const std::u32string &source, bool *ok = nullptr);
KAIWA_API std::u32string utf8ToUtf32(std::string_view source, bool *ok = nullptr);
KAIWA_API std::u16string utf32ToUtf16(const std::u32string &source, bool *ok = nullptr);
KAIWA_API std::u32string utf16ToUtf32(std::u16string_view source, bool *ok = nullptr);
} // namespace detail

template <typename T> std::string toUTF8(const std::basic_string<T, std::char_traits<T>, std::allocator<T>> &source)
{
    if (source.empty())
    {
        return std::string();
    }

    if constexpr (std::is_same_v<T, char>)
    {
        return std::string(source.begin(), source.end());
    }
#if defined(__cpp_char8_t)
    else if constexpr (std::is_same_v<T, char8_t>)
    {
        const auto *data = reinterpret_cast<const char *>(source.data()); // NOSONAR — char8_t to char
        return std::string(data, data + source.size());
    }
#endif
    else if constexpr (std::is_same_v<T, char32_t>)
    {
        return detail::utf32ToUtf8(std::u32string(source.begin(), source.end()));
    }
    else if constexpr (std::is_same_v<T, char16_t>)
    {
        std::u16string intermediate(source.begin(), source.end());
        bool ok = true;
        auto utf32 = detail::utf16ToUtf32(intermediate, &ok);
        return ok ? detail::utf32ToUtf8(utf32) : std::string();
    }
    else if constexpr (std::is_same_v<T, wchar_t>)
    {
        if constexpr (sizeof(wchar_t) == 2)
        {
            std::u16string intermediate(source.begin(), source.end());
            bool ok = true;
            auto utf32 = detail::utf16ToUtf32(intermediate, &ok);
            return ok ? detail::utf32ToUtf8(utf32) : std::string();
        }
        else
        {
            return detail::utf32ToUtf8(std::u32string(source.begin(), source.end()));
        }
    }
    else
    {
        static_assert(sizeof(T) == 0, "Unsupported character type for UTF-8 conversion");
    }
}

KAIWA_API std::string toUTF16(const std::u32string &source);

template <typename T>
void fromUTF8(const std::string &source, std::basic_string<T, std::char_traits<T>, std::allocator<T>> &result)
{
    result.clear();
    if (source.empty())
    {
        return;
    }

    if constexpr (std::is_same_v<T, char>)
    {
        result.assign(source.begin(), source.end());
        return;
    }
#if defined(__cpp_char8_t)
    else if constexpr (std::is_same_v<T, char8_t>)
    {
        const auto *begin = reinterpret_cast<const char8_t *>(source.data());
        result.assign(begin, begin + source.size());
        return;
    }
#endif

    bool ok = true;
    auto utf32 = detail::utf8ToUtf32(source, &ok);
    if (!ok)
    {
        result.clear();
        return;
    }

    if constexpr (std::is_same_v<T, char32_t>)
    {
        result.assign(utf32.begin(), utf32.end());
    }
    else if constexpr (std::is_same_v<T, char16_t>)
    {
        auto utf16 = detail::utf32ToUtf16(utf32, &ok);
        if (!ok)
        {
            result.clear();
            return;
        }
        result.assign(utf16.begin(), utf16.end());
    }
    else if constexpr (std::is_same_v<T, wchar_t>)
    {
        if constexpr (sizeof(wchar_t) == 2)
        {
            auto utf16 = detail::utf32ToUtf16(utf32, &ok);
            if (!ok)
            {
                result.clear();
                return;
            }
            result.assign(utf16.begin(), utf16.end());
        }
        else
        {
            result.assign(utf32.begin(), utf32.end());
        }
    }
    else
    {
        static_assert(sizeof(T) == 0, "Unsupported character type for UTF-8 conversion");
    }
}

KAIWA_API std::u32string toUTF32(const std::string &source);
KAIWA_API std::string fromUTF32(const std::u32string &source);
} // namespace UnicodeConvert