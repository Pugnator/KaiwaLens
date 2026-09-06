/**
 * @file popup_text.hpp
 * @brief Pure text geometry for the OCR result popups.
 *
 * These helpers decide *what the user is pointing at* and *where a highlight
 * goes* — the logic behind clicking a word, expanding a verb chain, and
 * underlining a grammar construction. They used to live as file-static
 * functions inside ocr_overlay_window.cc alongside GLFW/ImGui/Win32 globals,
 * which made the behaviour that carried real bugs (span mapping across
 * inserted separators, vertical layout, token boundaries) impossible to test.
 *
 * Nothing here touches a window, a device context, or global state, so it is
 * unit-testable directly (tests/cpp/ui/tst_popup_text.cc).
 */

#pragma once

#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace PopupText
{
/// Number of UTF-8 codepoints in a null-terminated string.
int utf8CharCount(const char *text);

/// Insert '\n' between each codepoint so a popup renders one glyph per line
/// (vertical Japanese text).
std::string verticalize(const std::string &text);

/// UTF-8 → UTF-16 and back (Win32 code pages, not byte-wise widening).
std::wstring utf8ToWide(const std::string &text);
std::string wideToUtf8(const std::wstring &text);

/// True for the separators the display inserts between tokens: the spaces
/// from tokenization and the newlines from verticalization.
bool isSeparator(wchar_t ch);

/**
 * @brief Bounds of the space/newline-delimited token containing @p index.
 * @return [begin, end) or {-1, -1} when @p index is out of range or lands
 *         on a separator run with no token.
 */
std::pair<int, int> tokenBoundsAt(const std::wstring &text, int index);

/**
 * @brief Locate @p surface inside display text, tolerating inserted
 *        separators.
 *
 * The display is tokenized ("向い て い ます") and may be verticalized
 * (one codepoint per line), while a construction's surface is contiguous
 * ("ています"). Matching therefore skips separators *inside* a candidate
 * match but never starts on one.
 *
 * @return [begin, end) in @p text, or {-1, -1} when not found.
 */
std::pair<int, int> findSpan(const std::wstring &text, const std::wstring &surface);

/// Copy [from, to) of @p text with separators removed — turns a display
/// span back into the raw surface for dictionary lookup.
std::wstring stripSeparators(const std::wstring &text, int from, int to);

/// A display string with its token boundaries carried explicitly.
struct DisplayTokens
{
    /// What to draw. Space separators removed; newlines kept, because in
    /// vertical text the newline IS the layout.
    std::wstring text;
    /// [begin, end) ranges over @ref text, one per token, in order.
    std::vector<std::pair<int, int>> tokens;
};

/**
 * @brief Remove the space separators and hand back the token ranges instead.
 *
 * The tokenized display inserts a space between tokens, and colouring and
 * hit-testing both used to recover the boundaries by scanning for those
 * spaces. That made the drawn string wider than the text it overlays - one
 * space per boundary, accumulating left to right - so the overlay drifted off
 * the source and had to be shrunk to fit (field report, 2026-09-06).
 *
 * Ranges are more accurate than scanning as well: a token that itself
 * contains a space could never be recovered by looking for spaces.
 */
DisplayTokens collapseTokenSeparators(const std::wstring &spaced);

/**
 * @brief The token range containing @p index, or {-1, -1}.
 *
 * The range-carrying counterpart of @ref tokenBoundsAt, for a display that no
 * longer has separators to scan for. A click between tokens (on a newline in
 * vertical text) belongs to no token and says so.
 */
std::pair<int, int> tokenBoundsIn(const std::vector<std::pair<int, int>> &tokens, int index);

/// Rendered size of the display text at a given font height, in pixels.
/// Supplied by the caller so the arithmetic below can be tested without a
/// device context — the same split furigana_layout uses for its measuring.
using MeasureAtHeight = std::function<std::pair<int, int>(int fontHeight)>;

/**
 * @brief The largest font height whose rendered text still fits the box.
 *
 * Overlay text should be the size of the text underneath it: the recognised
 * box's height IS the original glyph height, so that is where the search
 * starts, and it only shrinks when what will actually be drawn is wider than
 * the box.
 *
 * Estimating instead of measuring is what this replaces. The old rule divided
 * the box width by the raw character count, but the string that gets drawn has
 * a space inserted between every token, so it overflowed; and it assumed every
 * glyph is square, which is true for CJK and wrong for the dates and Latin
 * headlines that share a screen with it.
 *
 * @param boxW,boxH   The recognised box, in pixels.
 * @param measure     Rendered {width, height} at a candidate font height.
 * @param minHeight   Never return less than this: text too small to read
 *                    helps nobody, and a box that cannot hold its own text is
 *                    better overflowing than illegible.
 * @return a height in [minHeight, boxH].
 */
int fitFontHeight(int boxW, int boxH, const MeasureAtHeight &measure, int minHeight = 8);
} // namespace PopupText
