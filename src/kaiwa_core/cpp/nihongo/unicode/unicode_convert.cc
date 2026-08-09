#include "nihongo/unicode_convert.hpp"
#include "kaiwa_api.hpp"
#include "metrics/profiler.hpp"

#include <cstdint>

namespace
{
bool appendUtf8(char32_t codepoint, std::string &out)
{
    if (codepoint <= 0x7F)
    {
        out.push_back(static_cast<char>(codepoint));
        return true;
    }
    if (codepoint <= 0x7FF)
    {
        out.push_back(static_cast<char>(0xC0 | ((codepoint >> 6) & 0x1F)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        return true;
    }
    if (codepoint >= 0xD800 && codepoint <= 0xDFFF)
    {
        return false;
    }
    if (codepoint <= 0xFFFF)
    {
        out.push_back(static_cast<char>(0xE0 | ((codepoint >> 12) & 0x0F)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        return true;
    }
    if (codepoint <= 0x10FFFF)
    {
        out.push_back(static_cast<char>(0xF0 | ((codepoint >> 18) & 0x07)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 12) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | ((codepoint >> 6) & 0x3F)));
        out.push_back(static_cast<char>(0x80 | (codepoint & 0x3F)));
        return true;
    }
    return false;
}

bool decodeNextUtf8(const char *&it, const char *end, char32_t &out)
{
    if (it == end)
    {
        return false;
    }

    auto lead = static_cast<unsigned char>(*it); // NOSONAR — UTF-8 byte decoding
    std::size_t length = 0;
    char32_t codepoint = 0;

    if (lead < 0x80) // NOSONAR
    {
        length = 1;
        codepoint = lead; // NOSONAR
    }
    else if ((lead >> 5) == 0x6) // NOSONAR
    {
        length = 2;
        codepoint = lead & 0x1F; // NOSONAR
    }
    else if ((lead >> 4) == 0xE) // NOSONAR
    {
        length = 3;
        codepoint = lead & 0x0F; // NOSONAR
    }
    else if ((lead >> 3) == 0x1E) // NOSONAR
    {
        length = 4;
        codepoint = lead & 0x07; // NOSONAR
    }
    else
    {
        ++it;
        return false;
    }

    if (static_cast<std::size_t>(end - it) < length)
    {
        it = end;
        return false;
    }

    for (std::size_t offset = 1; offset < length; ++offset)
    {
        auto trail = static_cast<unsigned char>(*(it + offset)); // NOSONAR — UTF-8 continuation byte
        if ((trail >> 6) != 0x2)                                 // NOSONAR
        {
            it += offset;
            return false;
        }
        codepoint = static_cast<char32_t>((codepoint << 6) | (trail & 0x3F)); // NOSONAR
    }

    if ((length == 2 && codepoint <= 0x7F) || (length == 3 && codepoint <= 0x7FF) ||
        (length == 4 && codepoint <= 0xFFFF) || (codepoint >= 0xD800 && codepoint <= 0xDFFF) || codepoint > 0x10FFFF)
    {
        it += length;
        return false;
    }

    it += length;
    out = codepoint;
    return true;
}

bool appendUtf16(char32_t codepoint, std::u16string &out)
{
    if (codepoint <= 0xFFFF)
    {
        if (codepoint >= 0xD800 && codepoint <= 0xDFFF)
        {
            return false;
        }
        out.push_back(static_cast<char16_t>(codepoint));
        return true;
    }
    if (codepoint <= 0x10FFFF)
    {
        codepoint -= 0x10000;
        out.push_back(static_cast<char16_t>(0xD800 + ((codepoint >> 10) & 0x3FF)));
        out.push_back(static_cast<char16_t>(0xDC00 + (codepoint & 0x3FF)));
        return true;
    }
    return false;
}

bool decodeNextUtf16(const char16_t *&it, const char16_t *end, char32_t &out)
{
    if (it == end)
    {
        return false;
    }

    char16_t lead = *it++;

    if (lead >= 0xD800 && lead <= 0xDBFF)
    {
        if (it == end)
        {
            return false;
        }
        char16_t trail = *it;
        if (trail < 0xDC00 || trail > 0xDFFF)
        {
            return false;
        }
        ++it;
        out = static_cast<char32_t>(0x10000 + (((lead - 0xD800) << 10) | (trail - 0xDC00)));
        return true;
    }

    if (lead >= 0xDC00 && lead <= 0xDFFF)
    {
        return false;
    }

    out = static_cast<char32_t>(lead);
    return true;
}
} // namespace

namespace UnicodeConvert
{
std::string unicodeLiteral(const char32_t literal)
{
    RECORD_CALL();
    std::u32string lit32;
    lit32.push_back(literal);
    return detail::utf32ToUtf8(lit32);
}

std::string map2utf8(const uint32_t val)
{
    RECORD_CALL();
    std::u32string value;
    value.push_back(static_cast<char32_t>(val));
    return detail::utf32ToUtf8(value);
}

KAIWA_API std::string toUTF16(const std::u32string &source)
{
    RECORD_CALL();
    if (source.empty())
    {
        return std::string();
    }
    bool ok = true;
    auto utf8 = detail::utf32ToUtf8(source, &ok);
    return ok ? utf8 : std::string();
}

KAIWA_API std::u32string toUTF32(const std::string &source)
{
    RECORD_CALL();
    bool ok = true;
    auto result = detail::utf8ToUtf32(source, &ok);
    return ok ? result : std::u32string();
}

KAIWA_API std::string fromUTF32(const std::u32string &source)
{
    RECORD_CALL();
    bool ok = true;
    auto utf8 = detail::utf32ToUtf8(source, &ok);
    return ok ? utf8 : std::string();
}

namespace detail
{
KAIWA_API std::string utf32ToUtf8(const std::u32string &source, bool *ok)
{
    if (ok)
    {
        *ok = true;
    }

    std::string result;
    result.reserve(source.size() * 4);

    for (char32_t codepoint : source)
    {
        if (!appendUtf8(codepoint, result))
        {
            if (ok)
            {
                *ok = false;
            }
            return std::string();
        }
    }

    return result;
}

KAIWA_API std::u32string utf8ToUtf32(std::string_view source, bool *ok)
{
    if (ok)
    {
        *ok = true;
    }

    std::u32string result;
    result.reserve(source.size());

    const char *it = source.data();
    const char *end = it + source.size();

    while (it < end)
    {
        char32_t codepoint = 0;
        if (!decodeNextUtf8(it, end, codepoint))
        {
            if (ok)
            {
                *ok = false;
            }
            return std::u32string();
        }
        result.push_back(codepoint);
    }

    return result;
}

KAIWA_API std::u16string utf32ToUtf16(const std::u32string &source, bool *ok)
{
    if (ok)
    {
        *ok = true;
    }

    std::u16string result;
    result.reserve(source.size());

    for (char32_t codepoint : source)
    {
        if (!appendUtf16(codepoint, result))
        {
            if (ok)
            {
                *ok = false;
            }
            return std::u16string();
        }
    }

    return result;
}

KAIWA_API std::u32string utf16ToUtf32(std::u16string_view source, bool *ok)
{
    if (ok)
    {
        *ok = true;
    }

    std::u32string result;
    result.reserve(source.size());

    const char16_t *it = source.data();
    const char16_t *end = it + source.size();

    while (it < end)
    {
        char32_t codepoint = 0;
        if (!decodeNextUtf16(it, end, codepoint))
        {
            if (ok)
            {
                *ok = false;
            }
            return std::u32string();
        }
        result.push_back(codepoint);
    }

    return result;
}
} // namespace detail
} // namespace UnicodeConvert
