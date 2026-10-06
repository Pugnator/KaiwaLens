/**
 * @file popup_interaction.hh
 * @brief What pointing at, clicking and stepping through the words of a
 *        capture's popups mean - the policy, apart from any window.
 *
 * By word, since spec 025: the popups know their text as words (the
 * tokenizer's), and a decision is about word `index` of a popup. The
 * character-position form this replaced recovered the word from a caret
 * position in a text control; that control is gone, and so is the
 * recovery (research R11).
 *
 * Pure functions with no ImGui or Win32 in them, so cpp_tests pin every
 * rule: a construction wins over the word inside it; punctuation is shown
 * and never looked up; a hover is debounced on the word; Space steps over
 * words and skips what is not one; Escape has two stages.
 */
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace PopupInteraction
{

/// One word of a popup, as the popups know it.
struct Word
{
    std::string text;  ///< As recognised.
    bool word = false; ///< Japanese, so it can be looked up; false for punctuation, Latin, digits.
    int32_t span = -1; ///< The construction span it belongs to, or -1.
    /// The word runs past its construction on either side. The popup words
    /// are the scanner's, not the tokenizer's, so one word can hold a whole
    /// chain: 聞いておいてください is one word around ～ておく. The span
    /// still underlines it, but the construction does not speak for it.
    bool overhangs = false;
};

enum class Action
{
    None,           ///< nothing to do (not a word, out of range, debounced)
    LookupExact,    ///< look up `payload` verbatim (a construction, or the whole line)
    ScanFrom,       ///< scan `payload` for the longest dictionary match; `fallback` if none
    Dismiss,        ///< close everything, back to Idle
    ReturnToResults ///< close only the word card, keep the popups
};

struct Decision
{
    Action action = Action::None;
    std::string payload;
    std::string fallback; ///< used when a ScanFrom finds nothing
    /// What this decision is ABOUT, for the hover debounce: the
    /// construction's surface, or the word itself.
    std::string identity;
};

/**
 * @brief A click on word @p index.
 *
 * A construction wins over the word inside it: clicking anywhere in
 * ～なければならない explains the pattern, not one morpheme of it. A word
 * that only overlaps the construction (Word::overhangs) scans like any
 * other: looking up ておいて for 聞いておいてください found 手. Otherwise
 * the scan runs from the word through the rest of the line, so an
 * auxiliary chain resolves whole, with the word alone as the fallback.
 * Not a word (punctuation, Latin): nothing.
 *
 * @param spanSurfaces The surface of each construction span, by span index.
 */
Decision onClick(const std::vector<Word> &words, int32_t index, const std::vector<std::string> &spanSurfaces);

/// As a click, debounced: nothing when the word (or construction) is the one
/// already requested, so moving within a word does not re-issue the lookup.
Decision onHover(const std::vector<Word> &words, int32_t index, const std::vector<std::string> &spanSurfaces,
                 const std::string &lastRequested);

/// Japanese, or it is not looked up.
bool isWord(const std::string &utf8);

/// A word among all the popups: popup, then word, in reading order.
struct WordPosition
{
    int32_t popup = -1;
    int32_t token = -1;
    bool valid() const
    {
        return popup >= 0 && token >= 0;
    }
    bool operator==(const WordPosition &other) const
    {
        return popup == other.popup && token == other.token;
    }
};

/// The next (step > 0) or previous word from @p from over every popup's
/// words, skipping what is not a word, wrapping at the ends. From nowhere:
/// the first word, or the last when stepping back.
WordPosition stepWord(const std::vector<std::vector<bool>> &words, WordPosition from, int32_t step);

/// The keys onKey knows, by the codes Windows calls VK_ESCAPE and VK_RETURN -
/// which are also their ASCII codes, so no system header is needed to
/// name them (spec 026: this file compiles into cpp_tests on Linux).
constexpr uint32_t kKeyEscape = 0x1B;
constexpr uint32_t kKeyReturn = 0x0D;

/// A key on the popups: Escape closes the card first and the popups
/// second; Enter looks up the whole line.
Decision onKey(uint32_t virtualKey, bool inLookupMode, const std::string &wholeLine);

} // namespace PopupInteraction
