/**
 * @file popup_text.cc
 * @brief Text helpers for the OCR result popups (see popup_text.hh).
 */

#include "popup_text.hh"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <type_traits>

#include "text_utf.hh"

namespace PopupText
{
int32_t utf8CharCount(const char *text)
{
    if (text == nullptr)
    {
        return 0;
    }
    int32_t count = 0;
    while (*text)
    {
        const uint8_t lead = static_cast<uint8_t>(*text);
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
    return KaiwaText::widen(text);
}

std::string wideToUtf8(const std::wstring &text)
{
    return KaiwaText::narrow(text);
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
    // Through wchar_t's own unsigned type: wchar_t is signed on Linux, and
    // this says the value is taken as the bit pattern it is.
    const auto code = std::uint32_t{static_cast<std::make_unsigned_t<wchar_t>>(ch)};
    return (ch >= 0x3041 && ch <= 0x309F) ||                 // hiragana and its marks
           (ch >= 0x30A1 && ch <= 0x30FF && ch != 0x30FB) || // katakana, the long vowel mark
           (ch >= 0x3005 && ch <= 0x3007) ||                 // the iteration mark, shime, kanji zero
           (ch >= 0x3400 && ch <= 0x4DBF) || (ch >= 0x4E00 && ch <= 0x9FFF) || (ch >= 0xF900 && ch <= 0xFAFF) ||
           (ch >= 0xFF66 && ch <= 0xFF9F) || // half-width katakana
           // U+20000-U+3FFFF, where the rarer kanji are; not the emoji
           // planes, whose high surrogates are D83C-D83E. As UTF-16 (Windows)
           // a character there arrives as its high surrogate; as UTF-32
           // (Linux, where wchar_t is 32 bits) as itself (spec 026).
           (ch >= 0xD840 && ch <= 0xD8BF) || (code >= 0x20000 && code <= 0x3FFFF);
}

bool hasJapanese(const std::string &utf8)
{
    const std::wstring wide = utf8ToWide(utf8);
    return std::any_of(wide.begin(), wide.end(), isJapaneseChar);
}

namespace
{
/// Hiragana and katakana, small kana and the long vowel mark: what a reading is written in.
bool isKanaOnly(const std::wstring &text)
{
    return !text.empty() &&
           std::all_of(text.begin(), text.end(), [](wchar_t ch)
                       { return (ch >= 0x3041 && ch <= 0x3096) || (ch >= 0x30A1 && ch <= 0x30FA) || ch == 0x30FC; });
}

bool hasKanji(const std::wstring &text)
{
    return std::any_of(text.begin(), text.end(),
                       [](wchar_t ch)
                       {
                           return (ch >= 0x3400 && ch <= 0x4DBF) || (ch >= 0x4E00 && ch <= 0x9FFF) ||
                                  (ch >= 0xF900 && ch <= 0xFAFF) || ch == 0x3005 || (ch >= 0xD840 && ch <= 0xD8BF);
                       });
}

/// The reading's size across its line, at most, as a share of the line's.
/// Measured: 29 px of furigana over a 50 px line (0.58), padding included.
constexpr float kMaxRubyShare = 0.75f;
/// How far the reading may stand off its line, in the line's size.
constexpr float kMaxGapShare = 0.6f;
/// How far it may reach into its line: detector boxes overlap a little.
constexpr float kMaxOverlapShare = 0.3f;
} // namespace

std::vector<bool> printedFurigana(const std::vector<TextBox> &boxes, const std::vector<std::string> &texts)
{
    std::vector<bool> furigana(boxes.size(), false);
    if (texts.size() != boxes.size())
    {
        return furigana;
    }
    std::vector<std::wstring> wide;
    wide.reserve(texts.size());
    for (const auto &text : texts)
    {
        wide.push_back(utf8ToWide(text));
    }
    for (std::size_t r = 0; r < boxes.size(); ++r)
    {
        if (!isKanaOnly(wide[r]))
        {
            continue;
        }
        const TextBox &ruby = boxes[r];
        for (std::size_t b = 0; b < boxes.size() && !furigana[r]; ++b)
        {
            if (b == r || !hasKanji(wide[b]))
            {
                continue;
            }
            const TextBox &line = boxes[b];
            if (!line.vertical)
            {
                // Above the row, over it.
                const float centreX = ruby.x + ruby.w / 2.0f;
                const float bottom = ruby.y + ruby.h;
                furigana[r] = ruby.h <= kMaxRubyShare * line.h && centreX >= line.x && centreX <= line.x + line.w &&
                              line.y - bottom <= kMaxGapShare * line.h && bottom <= line.y + kMaxOverlapShare * line.h;
            }
            else
            {
                // Right of the column, beside it.
                const float centreY = ruby.y + ruby.h / 2.0f;
                const float right = line.x + line.w;
                furigana[r] = ruby.w <= kMaxRubyShare * line.w && centreY >= line.y && centreY <= line.y + line.h &&
                              ruby.x - right <= kMaxGapShare * line.w && ruby.x >= right - kMaxOverlapShare * line.w;
            }
        }
    }
    return furigana;
}

std::vector<LineVerdict> judgeLines(const std::vector<TextBox> &boxes, const std::vector<std::string> &texts,
                                    const std::vector<float> &confidences, bool hidePrintedFurigana)
{
    std::vector<LineVerdict> verdicts(boxes.size(), LineVerdict::Shown);
    if (texts.size() != boxes.size() || confidences.size() != boxes.size())
    {
        return verdicts;
    }
    const std::vector<bool> furigana =
        hidePrintedFurigana ? printedFurigana(boxes, texts) : std::vector<bool>(boxes.size(), false);
    for (std::size_t i = 0; i < boxes.size(); ++i)
    {
        if (confidences[i] < kMinLineConfidence)
        {
            verdicts[i] = LineVerdict::LowConfidence;
        }
        else if (furigana[i])
        {
            verdicts[i] = LineVerdict::PrintedFurigana;
        }
        else if (!hasJapanese(texts[i]))
        {
            verdicts[i] = LineVerdict::NoJapanese;
        }
    }
    return verdicts;
}

} // namespace PopupText
