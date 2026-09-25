/**
 * @file popup_text.cc
 * @brief Pure text geometry for the OCR result popups (see popup_text.hpp).
 */

#include "popup_text.hpp"

#include <algorithm>
#include <cmath>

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

std::string verticalize(const std::string &text)
{
    std::string result;
    result.reserve(text.size() * 2);
    bool first = true;
    const unsigned char *cursor = reinterpret_cast<const unsigned char *>(text.c_str());
    while (*cursor)
    {
        if (!first)
        {
            result += '\n';
        }
        first = false;

        int length = 1;
        if (*cursor >= 0xF0)
        {
            length = 4;
        }
        else if (*cursor >= 0xE0)
        {
            length = 3;
        }
        else if (*cursor >= 0xC0)
        {
            length = 2;
        }
        result.append(reinterpret_cast<const char *>(cursor), length);
        cursor += length;
    }
    return result;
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
    // Vertical writing when most boxes are taller than wide - the same
    // test the popups lay themselves out by. A tie is horizontal.
    std::size_t tall = 0;
    for (const auto &b : boxes)
    {
        tall += b.h > b.w * 1.5f ? 1 : 0;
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
           // planes, whose high surrogates are D83C-D83E.
           (ch >= 0xD840 && ch <= 0xD8BF);
}

bool hasJapanese(const std::string &utf8)
{
    const std::wstring wide = utf8ToWide(utf8);
    return std::any_of(wide.begin(), wide.end(), isJapaneseChar);
}

bool isSeparator(wchar_t ch)
{
    return ch == L' ' || ch == L'\n';
}

std::pair<int, int> tokenBoundsAt(const std::wstring &text, int index)
{
    const int length = static_cast<int>(text.size());
    if (length == 0 || index < 0 || index > length)
    {
        return {-1, -1};
    }

    int left = index;
    while (left > 0 && !isSeparator(text[left - 1]))
    {
        --left;
    }
    int right = index;
    while (right < length && !isSeparator(text[right]))
    {
        ++right;
    }

    if (left >= right)
    {
        return {-1, -1};
    }
    return {left, right};
}

std::pair<int, int> findSpan(const std::wstring &text, const std::wstring &surface)
{
    if (surface.empty() || text.empty())
    {
        return {-1, -1};
    }

    const int textLength = static_cast<int>(text.size());
    const int surfaceLength = static_cast<int>(surface.size());

    for (int start = 0; start < textLength; ++start)
    {
        // A match may not begin on a separator — that would let a span start in
        // the gap between tokens and report a misleading highlight range.
        if (isSeparator(text[start]))
        {
            continue;
        }

        int cursor = start;
        int matched = 0;
        while (cursor < textLength && matched < surfaceLength)
        {
            if (text[cursor] == surface[matched])
            {
                ++cursor;
                ++matched;
            }
            else if (matched > 0 && isSeparator(text[cursor]))
            {
                ++cursor; // separator inserted by tokenization/verticalization
            }
            else
            {
                break;
            }
        }

        if (matched == surfaceLength)
        {
            return {start, cursor};
        }
    }

    return {-1, -1};
}

std::wstring stripSeparators(const std::wstring &text, int from, int to)
{
    const int length = static_cast<int>(text.size());
    from = from < 0 ? 0 : from;
    to = to > length ? length : to;

    std::wstring result;
    result.reserve(static_cast<size_t>(to > from ? to - from : 0));
    for (int i = from; i < to; ++i)
    {
        if (!isSeparator(text[i]))
        {
            result += text[i];
        }
    }
    return result;
}
int fitFontHeight(int boxW, int boxH, const MeasureAtHeight &measure, int minHeight)
{
    const int floorH = (std::max)(1, minHeight);
    if (boxW <= 0 || boxH <= 0 || !measure)
    {
        return floorH;
    }
    const int ceilingH = (std::max)(floorH, boxH);

    const auto fits = [&](int height)
    {
        const auto [w, h] = measure(height);
        return w <= boxW && h <= boxH;
    };

    // The box's own height first: when the text fits at that size - the
    // ordinary case for a line of CJK - nothing is shrunk at all and the
    // overlay matches the text underneath it.
    if (fits(ceilingH))
    {
        return ceilingH;
    }

    // Binary search rather than one proportional guess: a proportional guess
    // assumes width scales linearly with font height, which is close but not
    // exact once hinting and per-glyph advance rounding are involved, and the
    // error lands on the side that overflows.
    int lo = floorH;
    int hi = ceilingH;
    int best = floorH;
    while (lo <= hi)
    {
        const int mid = lo + (hi - lo) / 2;
        if (fits(mid))
        {
            best = mid;
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }
    return best;
}

int fitFontWidth(int boxW, int natural, int naturalAvg, const MeasureAtWidth &measure, float minScale, float maxScale,
                 int minAvgPx)
{
    // Nothing to measure against, or nothing to correct.
    if (boxW <= 0 || natural <= 0 || naturalAvg <= 0 || !measure)
    {
        return 0;
    }

    // Within a couple of pixels the natural aspect is already right, and
    // distorting a font to chase rounding is worse than leaving it alone.
    if (std::abs(natural - boxW) <= 2)
    {
        return 0;
    }

    // Two floors, and the tighter one wins. The ratio protects big text from
    // being distorted out of shape; the pixel floor protects small text, where
    // the same ratio still lands below what any glyph survives. Small text is
    // where this was reported.
    const int relativeFloor = static_cast<int>(std::lround(naturalAvg * minScale));
    const int lowest = (std::max)(1, (std::max)(relativeFloor, minAvgPx));
    const int highest = (std::max)(lowest, static_cast<int>(std::lround(naturalAvg * maxScale)));

    // The floor is already wider than the font draws naturally: this is small
    // text that would have to be condensed below legibility to fit. Decline,
    // and let the caller shrink it instead.
    if (lowest > naturalAvg && boxW < natural)
    {
        return 0;
    }

    // Largest width that still fits, same shape as the height search above and
    // for the same reason: advance widths are integers and do not scale
    // linearly, so the proportional guess lands on the overflowing side often
    // enough to matter.
    int lo = lowest;
    int hi = highest;
    int best = 0;
    while (lo <= hi)
    {
        const int mid = lo + (hi - lo) / 2;
        if (measure(mid) <= boxW)
        {
            best = mid;
            lo = mid + 1;
        }
        else
        {
            hi = mid - 1;
        }
    }

    // Everything in range overflows: the text is far wider than the box even
    // fully condensed. Keep the natural aspect and let the height search do
    // the shrinking, rather than returning the narrowest possible glyphs.
    if (best == 0)
    {
        return 0;
    }
    return best;
}

DisplayTokens collapseTokenSeparators(const std::wstring &spaced)
{
    DisplayTokens out;
    out.text.reserve(spaced.size());

    int tokenStart = -1;
    const auto closeToken = [&]
    {
        if (tokenStart >= 0)
        {
            out.tokens.emplace_back(tokenStart, static_cast<int>(out.text.size()));
            tokenStart = -1;
        }
    };

    for (const wchar_t ch : spaced)
    {
        if (ch == L' ')
        {
            // Dropped: it is a boundary marker, not something the source has.
            closeToken();
            continue;
        }
        if (ch == L'\n')
        {
            // Kept: vertical text is laid out by these, so removing them would
            // collapse the column into one line.
            closeToken();
            out.text.push_back(ch);
            continue;
        }
        if (tokenStart < 0)
        {
            tokenStart = static_cast<int>(out.text.size());
        }
        out.text.push_back(ch);
    }
    closeToken();
    return out;
}

DisplayTokens verticalizeTokens(const DisplayTokens &flat)
{
    DisplayTokens out;
    const std::size_t n = flat.text.size();
    out.text.reserve(n * 2);
    // Where each unit of the flat text starts and ends in the column.
    std::vector<int> startAt(n, 0);
    std::vector<int> endAt(n, 0);
    std::size_t i = 0;
    while (i < n)
    {
        const wchar_t ch = flat.text[i];
        const bool pair =
            ch >= 0xD800 && ch <= 0xDBFF && i + 1 < n && flat.text[i + 1] >= 0xDC00 && flat.text[i + 1] <= 0xDFFF;
        const std::size_t units = pair ? 2 : 1;
        // A line break between glyphs; a break the flat text already has
        // is kept as it is, not doubled.
        if (!out.text.empty() && out.text.back() != L'\n' && ch != L'\n')
        {
            out.text.push_back(L'\n');
        }
        for (std::size_t k = 0; k < units; ++k)
        {
            startAt[i + k] = static_cast<int>(out.text.size());
            out.text.push_back(flat.text[i + k]);
            endAt[i + k] = static_cast<int>(out.text.size());
        }
        i += units;
    }
    for (const auto &[begin, end] : flat.tokens)
    {
        if (begin < 0 || end <= begin || static_cast<std::size_t>(end) > n)
        {
            continue;
        }
        out.tokens.emplace_back(startAt[static_cast<std::size_t>(begin)], endAt[static_cast<std::size_t>(end) - 1]);
    }
    return out;
}

std::pair<int, int> tokenBoundsIn(const std::vector<std::pair<int, int>> &tokens, int index)
{
    // The token that holds the index. Tokens touch - the display carries
    // no separators - so the start of one is the end of the one before;
    // matching ends first handed every word's first glyph to the word
    // before it (field report: Space showed the previous word).
    for (const auto &[begin, end] : tokens)
    {
        if (index >= begin && index < end)
        {
            return {begin, end};
        }
    }
    // Only then a token that ends exactly here: the end of the text, or of
    // a vertical line, where nothing else can claim it.
    for (const auto &[begin, end] : tokens)
    {
        if (index == end && end > begin)
        {
            return {begin, end};
        }
    }
    return {-1, -1};
}

int glyphIndexFromCaret(int caret, int point, int caretPoint)
{
    return caret > 0 && point < caretPoint ? caret - 1 : caret;
}

} // namespace PopupText
