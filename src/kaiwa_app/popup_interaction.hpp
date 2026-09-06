/**
 * @file popup_interaction.hpp
 * @brief Interaction policy for the OCR result popups.
 *
 * Separates *what should happen* from *how the message arrived*. The window
 * procedures do Win32 hit-testing (EM_CHARFROMPOS) and then execute whatever
 * this layer decides; every branch that has historically carried a bug —
 * clicking a construction vs. a token vs. a separator, hover debouncing,
 * ESC's two-stage dismissal — is a pure function here and unit-tested in
 * tests/cpp/ui/tst_popup_interaction.cc.
 *
 * Deliberately free of dictionary/Lua calls: a lookup that needs the
 * deinflection scan is returned as ScanFrom with the raw tail, and the caller
 * runs Grammar::scanLookupPrefix on it (itself covered by the Lua suites).
 */

#pragma once

#include <string>
#include <utility>
#include <vector>

namespace PopupInteraction
{
/// A recognized grammar construction, in display-text coordinates.
struct Span
{
    int begin = 0;
    int end = 0;
    std::string surface; ///< raw (separator-free) matched text
};

enum class Action
{
    None,           ///< nothing to do (separator, out of range, debounced)
    LookupExact,    ///< look up `payload` verbatim (construction, whole line)
    ScanFrom,       ///< scan `payload` for the longest match; `fallback` if none
    Dismiss,        ///< close everything, back to Idle
    ReturnToResults ///< close only the word card, keep the popups
};

struct Decision
{
    Action action = Action::None;
    std::string payload;
    std::string fallback; ///< used when a ScanFrom finds nothing

    /// The text this decision would ultimately request, ignoring scanning.
    /// Handy for debounce bookkeeping and assertions.
    const std::string &requested() const
    {
        return payload;
    }
};

/**
 * @brief Decide what a click at @p charIndex in @p display means.
 *
 * A click inside a construction span looks the whole pattern up; otherwise
 * the token under the cursor becomes the start of a scan so verb chains
 * resolve whole (向い → 向いています).
 */
Decision onClick(const std::wstring &display, int charIndex, const std::vector<Span> &spans,
                 const std::vector<std::pair<int, int>> &tokens = {});

/**
 * @brief Same as onClick, with debouncing: returns Action::None when the
 * resolved text equals @p lastRequested, so sweeping the mouse across one
 * word does not re-issue lookups.
 */
Decision onHover(const std::wstring &display, int charIndex, const std::vector<Span> &spans,
                 const std::string &lastRequested, const std::vector<std::pair<int, int>> &tokens = {});

/**
 * @brief Keyboard policy. ESC dismisses in two stages (card first, then
 * popups); Enter looks up the whole recognized line.
 * @param inLookupMode true when the word card is currently open.
 */
Decision onKey(unsigned virtualKey, bool inLookupMode, const std::string &wholeLine);
} // namespace PopupInteraction
