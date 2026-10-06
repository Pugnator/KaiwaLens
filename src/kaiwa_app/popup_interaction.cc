/**
 * @file popup_interaction.cc
 * @brief The popups' interaction policy, by word (spec 025 T021).
 */

#include "popup_interaction.hh"

#include "popup_text.hh"
#include <cstdint>

namespace PopupInteraction
{

bool isWord(const std::string &utf8)
{
    // Japanese, or it is not looked up: a Latin name in a subtitle, (ANA)
    // in brackets, a score or a full-width digit found no entry anyway and
    // opened an empty card (field reports, 2026-09-24).
    return PopupText::hasJapanese(utf8);
}

Decision onClick(const std::vector<Word> &words, int32_t index, const std::vector<std::string> &spanSurfaces)
{
    Decision decision;
    if (index < 0 || index >= static_cast<int32_t>(words.size()))
    {
        return decision;
    }
    const Word &word = words[static_cast<std::size_t>(index)];

    // A construction wins over the word inside it, and only inside it.
    if (!word.overhangs && word.span >= 0 && word.span < static_cast<int32_t>(spanSurfaces.size()) &&
        !spanSurfaces[static_cast<std::size_t>(word.span)].empty())
    {
        decision.action = Action::LookupExact;
        decision.payload = spanSurfaces[static_cast<std::size_t>(word.span)];
        decision.identity = decision.payload;
        return decision;
    }

    if (!word.word)
    {
        return decision; // punctuation: shown, never looked up
    }

    // Scan from the word through the rest of the line so auxiliary chains
    // resolve whole; the word alone is the fallback.
    decision.action = Action::ScanFrom;
    for (std::size_t i = static_cast<std::size_t>(index); i < words.size(); ++i)
    {
        decision.payload += words[i].text;
    }
    decision.fallback = word.text;
    decision.identity = word.text;
    return decision;
}

Decision onHover(const std::vector<Word> &words, int32_t index, const std::vector<std::string> &spanSurfaces,
                 const std::string &lastRequested)
{
    Decision decision = onClick(words, index, spanSurfaces);
    if (decision.action == Action::None)
    {
        return decision;
    }
    // Debounce on what the user is pointing at, so moving within one word
    // does not re-issue the lookup. The identity is the word or the
    // construction, never the scan input: that is the same for every word
    // of a chain and would not tell two words apart.
    if (!decision.identity.empty() && decision.identity == lastRequested)
    {
        return Decision{};
    }
    return decision;
}

WordPosition stepWord(const std::vector<std::vector<bool>> &words, WordPosition from, int32_t step)
{
    // Every word in reading order, and where `from` sits among them.
    std::vector<WordPosition> order;
    std::vector<bool> isWordAt;
    int32_t at = -1;
    for (int32_t p = 0; p < static_cast<int32_t>(words.size()); ++p)
    {
        for (int32_t t = 0; t < static_cast<int32_t>(words[static_cast<std::size_t>(p)].size()); ++t)
        {
            if (from == WordPosition{p, t})
            {
                at = static_cast<int32_t>(order.size());
            }
            order.push_back({p, t});
            isWordAt.push_back(words[static_cast<std::size_t>(p)][static_cast<std::size_t>(t)]);
        }
    }
    const int32_t count = static_cast<int32_t>(order.size());
    if (count == 0)
    {
        return {};
    }
    const int32_t direction = step < 0 ? -1 : 1;
    if (at < 0)
    {
        at = direction > 0 ? -1 : count; // one before the first, or one after the last
    }
    for (int32_t i = 1; i <= count; ++i)
    {
        const int32_t index = ((at + direction * i) % count + count) % count;
        if (isWordAt[static_cast<std::size_t>(index)])
        {
            return order[static_cast<std::size_t>(index)];
        }
    }
    return {};
}

Decision onKey(uint32_t virtualKey, bool inLookupMode, const std::string &wholeLine)
{
    Decision decision;
    switch (virtualKey)
    {
    case kKeyEscape:
        // Two stages: the first ESC closes the word card and leaves the
        // recognized text on screen; the second clears everything.
        decision.action = inLookupMode ? Action::ReturnToResults : Action::Dismiss;
        break;
    case kKeyReturn:
        if (!wholeLine.empty())
        {
            decision.action = Action::LookupExact;
            decision.payload = wholeLine;
            decision.identity = wholeLine;
        }
        break;
    default:
        break;
    }
    return decision;
}

} // namespace PopupInteraction
