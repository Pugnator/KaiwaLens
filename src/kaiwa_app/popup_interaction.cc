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
