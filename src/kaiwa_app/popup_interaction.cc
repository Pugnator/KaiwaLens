/**
 * @file popup_interaction.cc
 * @brief Interaction policy for the OCR result popups (see the header).
 */

#include "popup_interaction.hpp"
#include "popup_text.hpp"

#include <algorithm>

#ifndef VK_ESCAPE
#define VK_ESCAPE 0x1B
#endif
#ifndef VK_RETURN
#define VK_RETURN 0x0D
#endif

namespace PopupInteraction
{
namespace
{
/// A letter, a digit, kana or a kanji - what a word is made of.
bool isWordChar(wchar_t c)
{
    if ((c >= L'0' && c <= L'9') || (c >= L'A' && c <= L'Z') || (c >= L'a' && c <= L'z'))
    {
        return true;
    }
    if (c >= 0x00C0 && c <= 0x024F) // Latin letters with accents, but not the signs among them
    {
        return c != 0x00D7 && c != 0x00F7;
    }
    if (c >= 0x0370 && c <= 0x04FF) // Greek, Cyrillic
    {
        return true;
    }
    if (c >= 0x3041 && c <= 0x309F) // hiragana
    {
        return true;
    }
    if (c >= 0x30A1 && c <= 0x30FF) // katakana, and the long vowel mark, but not the middle dot
    {
        return c != 0x30FB;
    }
    if (c >= 0x3005 && c <= 0x3007) // the iteration mark, shime, and the kanji zero
    {
        return true;
    }
    if ((c >= 0x3400 && c <= 0x4DBF) || (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF))
    {
        return true; // kanji
    }
    if (c >= 0xD800 && c <= 0xDFFF)
    {
        return true; // half of a character beyond U+FFFF, where the rarer kanji are
    }
    if ((c >= 0xFF10 && c <= 0xFF19) || (c >= 0xFF21 && c <= 0xFF3A) || (c >= 0xFF41 && c <= 0xFF5A))
    {
        return true; // full-width digits and letters
    }
    return c >= 0xFF66 && c <= 0xFF9F; // half-width katakana
}

const Span *spanAt(const std::vector<Span> &spans, int charIndex)
{
    const auto hit = std::find_if(spans.begin(), spans.end(), [charIndex](const Span &span)
                                  { return charIndex >= span.begin && charIndex < span.end; });
    return hit == spans.end() ? nullptr : &(*hit);
}
} // namespace

Decision onClick(const std::wstring &display, int charIndex, const std::vector<Span> &spans,
                 const std::vector<std::pair<int, int>> &tokens)
{
    Decision decision;

    // A construction wins over the token inside it: clicking anywhere in
    // ～なければならない should explain the pattern, not one morpheme of it.
    if (const Span *span = spanAt(spans, charIndex); span != nullptr && !span->surface.empty())
    {
        decision.action = Action::LookupExact;
        decision.payload = span->surface;
        return decision;
    }

    // Ranges when the display carries them; scanning for separators only for
    // a display built the old way (and for the tests that pin that behaviour).
    const auto bounds =
        tokens.empty() ? PopupText::tokenBoundsAt(display, charIndex) : PopupText::tokenBoundsIn(tokens, charIndex);
    if (bounds.first < 0)
    {
        return decision; // separator or out of range — nothing to look up
    }

    if (!isWord(PopupText::stripSeparators(display, bounds.first, bounds.second)))
    {
        return decision; // punctuation: shown, never looked up
    }

    // Scan from the token start through the rest of the line so auxiliary
    // chains resolve whole; the token alone is the fallback.
    decision.action = Action::ScanFrom;
    decision.payload =
        PopupText::wideToUtf8(PopupText::stripSeparators(display, bounds.first, static_cast<int>(display.size())));
    decision.fallback = PopupText::wideToUtf8(PopupText::stripSeparators(display, bounds.first, bounds.second));

    if (decision.payload.empty() && decision.fallback.empty())
    {
        decision.action = Action::None;
    }
    return decision;
}

Decision onHover(const std::wstring &display, int charIndex, const std::vector<Span> &spans,
                 const std::string &lastRequested, const std::vector<std::pair<int, int>> &tokens)
{
    Decision decision = onClick(display, charIndex, spans, tokens);
    if (decision.action == Action::None)
    {
        return decision;
    }

    // Debounce on what the user is pointing at, so moving within one word
    // does not re-issue the lookup. Compare the token/construction rather
    // than the scan input: the scan tail is identical for every position
    // inside a token, but so is the token — either works — while comparing
    // the *fallback* also keeps constructions and words distinguishable.
    const std::string &identity = decision.action == Action::LookupExact ? decision.payload : decision.fallback;
    if (!identity.empty() && identity == lastRequested)
    {
        return Decision{};
    }
    return decision;
}

bool isWord(const std::wstring &token)
{
    return std::any_of(token.begin(), token.end(), isWordChar);
}

WordPosition stepWord(const std::vector<std::vector<bool>> &words, WordPosition from, int step)
{
    // Every token in reading order, and where `from` sits among them.
    std::vector<WordPosition> order;
    std::vector<bool> isWordAt;
    int at = -1;
    for (int p = 0; p < static_cast<int>(words.size()); ++p)
    {
        for (int t = 0; t < static_cast<int>(words[p].size()); ++t)
        {
            if (from == WordPosition{p, t})
            {
                at = static_cast<int>(order.size());
            }
            order.push_back({p, t});
            isWordAt.push_back(words[p][t]);
        }
    }
    const int count = static_cast<int>(order.size());
    if (count == 0)
    {
        return {};
    }
    const int direction = step < 0 ? -1 : 1;
    if (at < 0)
    {
        at = direction > 0 ? -1 : count; // one before the first, or one after the last
    }
    for (int i = 1; i <= count; ++i)
    {
        const int index = ((at + direction * i) % count + count) % count;
        if (isWordAt[index])
        {
            return order[index];
        }
    }
    return {};
}

Decision onKey(unsigned virtualKey, bool inLookupMode, const std::string &wholeLine)
{
    Decision decision;
    switch (virtualKey)
    {
    case VK_ESCAPE:
        // Two stages: the first ESC closes the word card and leaves the
        // recognized text on screen; the second clears everything.
        decision.action = inLookupMode ? Action::ReturnToResults : Action::Dismiss;
        break;
    case VK_RETURN:
        if (!wholeLine.empty())
        {
            decision.action = Action::LookupExact;
            decision.payload = wholeLine;
        }
        break;
    default:
        break;
    }
    return decision;
}
} // namespace PopupInteraction
