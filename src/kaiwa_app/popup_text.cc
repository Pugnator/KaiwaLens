/**
 * @file popup_text.cc
 * @brief Text helpers for the OCR result popups (see popup_text.hpp).
 */

#include "popup_text.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>

// Only utf8ToWide/wideToUtf8 need the platform; the rest of this file is pure
// text geometry. The non-Windows path exists so the UI-logic tests still build
// and run on the Linux CI runner — the app itself is Windows-only, but the
// geometry these tests cover is not, and dropping the coverage off-Windows
// would mean the suite that guards click targets never runs in CI.
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace PopupText
{
int utf8CharCount(const char *text)
{
    if (text == nullptr)
    {
        return 0;
    }
    int count = 0;
    while (*text)
    {
        const unsigned char lead = static_cast<unsigned char>(*text);
        if (lead < 0x80)
        {
            text += 1;
        }
        else if (lead < 0xE0)
        {
            text += 2;
        }
        else if (lead < 0xF0)
        {
            text += 3;
        }
        else
        {
            text += 4;
        }
        ++count;
    }
    return count;
}

std::wstring utf8ToWide(const std::string &text)
{
    if (text.empty())
    {
        return {};
    }
#ifdef _WIN32
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), wide.data(), length);
    return wide;
#else
    // wchar_t is 32-bit here, so every code point fits directly and no
    // surrogate pairing is needed (unlike the UTF-16 Windows path).
    std::wstring wide;
    wide.reserve(text.size());
    for (size_t i = 0; i < text.size();)
    {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        char32_t code = 0;
        size_t extra = 0;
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
        if (i + extra >= text.size())
        {
            break; // truncated sequence: drop the tail rather than read past it
        }
        for (size_t k = 1; k <= extra; ++k)
        {
            code = (code << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        wide.push_back(static_cast<wchar_t>(code));
        i += extra + 1;
    }
    return wide;
#endif
}

std::string wideToUtf8(const std::wstring &text)
{
    if (text.empty())
    {
        return {};
    }
#ifdef _WIN32
    const int length =
        WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string utf8(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), utf8.data(), length, nullptr, nullptr);
    return utf8;
#else
    std::string utf8;
    utf8.reserve(text.size() * 3);
    for (const wchar_t wide : text)
    {
        const char32_t code = static_cast<char32_t>(wide);
        if (code < 0x80)
        {
            utf8.push_back(static_cast<char>(code));
        }
        else if (code < 0x800)
        {
            utf8.push_back(static_cast<char>(0xC0 | (code >> 6)));
            utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else if (code < 0x10000)
        {
            utf8.push_back(static_cast<char>(0xE0 | (code >> 12)));
            utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
        else
        {
            utf8.push_back(static_cast<char>(0xF0 | (code >> 18)));
            utf8.push_back(static_cast<char>(0x80 | ((code >> 12) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
            utf8.push_back(static_cast<char>(0x80 | (code & 0x3F)));
        }
    }
    return utf8;
#endif
}

TextBox boxAround(const std::vector<std::pair<float, float>> &corners)
{
    if (corners.empty())
    {
        return {};
    }
    float left = corners.front().first;
    float right = left;
    float top = corners.front().second;
    float bottom = top;
    for (const auto &[x, y] : corners)
    {
        left = std::min(left, x);
        right = std::max(right, x);
        top = std::min(top, y);
        bottom = std::max(bottom, y);
    }
    return {left, top, right - left, bottom - top};
}

std::vector<std::size_t> readingOrder(const std::vector<TextBox> &boxes)
{
    std::vector<std::size_t> order(boxes.size());
    for (std::size_t i = 0; i < order.size(); ++i)
    {
        order[i] = i;
    }
    if (boxes.empty())
    {
        return order;
    }
    // Vertical writing when the engine read most boxes as vertical - the
    // decision the popups lay themselves out by too (spec 025 R8; this used
    // to re-derive it from the boxes' shape). A tie is horizontal.
    std::size_t tall = 0;
    for (const auto &b : boxes)
    {
        tall += b.vertical ? 1 : 0;
    }
    const bool vertical = tall * 2 > boxes.size();

    // Along the writing direction's cross axis: the coordinate that groups
    // boxes into a line (a column's x, a row's y), the extent on that axis,
    // and the coordinate that orders boxes within the line.
    const auto across = [&](std::size_t i)
    { return vertical ? boxes[i].x + boxes[i].w * 0.5f : boxes[i].y + boxes[i].h * 0.5f; };
    const auto extent = [&](std::size_t i) { return vertical ? boxes[i].w : boxes[i].h; };
    const auto along = [&](std::size_t i) { return vertical ? boxes[i].y : boxes[i].x; };

    // Lines first: right to left for columns, top to bottom for rows.
    std::stable_sort(order.begin(), order.end(), [&](std::size_t a, std::size_t b)
                     { return vertical ? across(a) > across(b) : across(a) < across(b); });

    // Then group neighbours on the cross axis into one line and sort each
    // line along the writing direction.
    std::vector<std::size_t> result;
    result.reserve(order.size());
    std::size_t start = 0;
    while (start < order.size())
    {
        std::size_t end = start + 1;
        float lineCentre = across(order[start]);
        float lineExtent = extent(order[start]);
        while (end < order.size())
        {
            const std::size_t i = order[end];
            const float tolerance = std::max(lineExtent, extent(i)) * 0.6f;
            if (std::abs(across(i) - lineCentre) > tolerance)
            {
                break;
            }
            lineCentre =
                (lineCentre * static_cast<float>(end - start) + across(i)) / static_cast<float>(end - start + 1);
            lineExtent = std::max(lineExtent, extent(i));
            ++end;
        }
        std::stable_sort(order.begin() + static_cast<std::ptrdiff_t>(start),
                         order.begin() + static_cast<std::ptrdiff_t>(end),
                         [&](std::size_t a, std::size_t b) { return along(a) < along(b); });
        result.insert(result.end(), order.begin() + static_cast<std::ptrdiff_t>(start),
                      order.begin() + static_cast<std::ptrdiff_t>(end));
        start = end;
    }
    return result;
}

bool isJapaneseChar(wchar_t ch)
{
    return (ch >= 0x3041 && ch <= 0x309F) ||                 // hiragana and its marks
           (ch >= 0x30A1 && ch <= 0x30FF && ch != 0x30FB) || // katakana, the long vowel mark
           (ch >= 0x3005 && ch <= 0x3007) ||                 // the iteration mark, shime, kanji zero
           (ch >= 0x3400 && ch <= 0x4DBF) || (ch >= 0x4E00 && ch <= 0x9FFF) || (ch >= 0xF900 && ch <= 0xFAFF) ||
           (ch >= 0xFF66 && ch <= 0xFF9F) || // half-width katakana
           // U+20000-U+3FFFF, where the rarer kanji are; not the emoji
           // planes, whose high surrogates are D83C-D83E. As UTF-16 (Windows)
           // a character there arrives as its high surrogate; as UTF-32
           // (Linux, where wchar_t is 32 bits) as itself (spec 026).
           (ch >= 0xD840 && ch <= 0xD8BF) ||
           (static_cast<std::uint32_t>(ch) >= 0x20000 && static_cast<std::uint32_t>(ch) <= 0x3FFFF);
}

bool hasJapanese(const std::string &utf8)
{
    const std::wstring wide = utf8ToWide(utf8);
    return std::any_of(wide.begin(), wide.end(), isJapaneseChar);
}

} // namespace PopupText
