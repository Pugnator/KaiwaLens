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

#include <cstddef>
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

/// Kana (not the middle dot), a kanji, an iteration mark, half-width
/// katakana, or the first half of a kanji beyond U+FFFF - what makes text
/// Japanese. Not Latin or full-width letters, digits, punctuation or emoji.
bool isJapaneseChar(wchar_t ch);

/// A recognised box, in the capture's pixels.
struct TextBox
{
    float x = 0.0f;
    float y = 0.0f;
    float w = 0.0f;
    float h = 0.0f;
};

/// The box around a quad's corners, as the detector reports them.
TextBox boxAround(const std::vector<std::pair<float, float>> &corners);

/**
 * @brief The order a reader takes @p boxes in.
 *
 * The detector returns boxes in the order its contours came out, which is
 * no order at all. Horizontal writing reads rows top to bottom and each row
 * left to right; vertical writing - when most boxes are taller than wide,
 * the popups' own test - reads columns RIGHT to left and each column top to
 * bottom. Boxes whose centres lie within the other's extent share a row or
 * column. Everything downstream - the popups, Space stepping through them,
 * the strip's line - takes the boxes in this order, so a two-column
 * vertical subtitle is read as its author wrote it.
 *
 * @return indices into @p boxes, every one exactly once.
 */
std::vector<std::size_t> readingOrder(const std::vector<TextBox> &boxes);

/// Whether @p utf8 holds any Japanese (isJapaneseChar).
/// A recognised box without any is not what KaiwaLens reads: English UI
/// text, a score, noise. It is not shown at all.
bool hasJapanese(const std::string &utf8);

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
 * @brief Lay a collapsed display out vertically - one glyph per line - with
 * the token ranges carried along.
 *
 * Vertical popups used to verticalize the text first and collapse after,
 * and the collapse closes a token at every newline: every glyph became its
 * own token, and clicking ワ in ワールド highlighted and looked up ワ alone
 * (field report, 2026-09-25). Tokenize flat, then lay out. A surrogate
 * pair is one glyph and stays on one line.
 */
DisplayTokens verticalizeTokens(const DisplayTokens &flat);

/**
 * @brief The token range containing @p index, or {-1, -1}.
 *
 * The range-carrying counterpart of @ref tokenBoundsAt, for a display that no
 * longer has separators to scan for. A click between tokens (on a newline in
 * vertical text) belongs to no token and says so.
 */
std::pair<int, int> tokenBoundsIn(const std::vector<std::pair<int, int>> &tokens, int index);

/**
 * @brief The glyph under a point, from the caret position a RichEdit
 * reports for it.
 *
 * EM_CHARFROMPOS answers with the NEAREST CARET POSITION, not the glyph:
 * a point in the right part of glyph i comes back as i + 1 (measured in
 * tst_richedit_hittest). With tokens that touch, i + 1 is the next
 * word's first glyph. A point before where that caret sits is in the
 * glyph to its left.
 * @param caret      what EM_CHARFROMPOS returned
 * @param point      the point's coordinate along the line (x)
 * @param caretPoint EM_POSFROMCHAR's coordinate for @p caret on that axis
 */
int glyphIndexFromCaret(int caret, int point, int caretPoint);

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

/// Rendered width of the display text at a given average character width
/// (GDI's lfWidth), in pixels. 0 means "the font's own aspect ratio".
using MeasureAtWidth = std::function<int(int avgCharWidth)>;

/**
 * @brief The average character width at which the text spans the box.
 *
 * Sizing by height alone leaves the drawn string narrower than the box
 * whenever it has fewer or narrower glyphs than the original - which is most
 * of the time, since the display text collapses token separators and the
 * recogniser's reading of a line is rarely the same width as the line. The
 * text is then left-aligned, so the first glyph lands correctly and every
 * glyph after it drifts, the error growing left to right. That drift is what
 * a player sees as "the characters are offset" (field report, 2026-09-10).
 *
 * Stretching horizontally fixes the ends and therefore the middle: the first
 * glyph sits on the box's left edge, the last on its right, and the ones
 * between land near the originals they cover. It is only ever an
 * approximation - the overlay string and the source line need not have the
 * same number of glyphs - but it is the difference between an overlay that
 * tracks the text and one that slides off it.
 *
 * @param boxW      The recognised box width, in pixels.
 * @param natural   Rendered width at the font's own aspect (measure(0)).
 *                  When this is 0 the font cannot be measured and the
 *                  natural aspect is kept.
 * @param naturalAvg The font's own average character width at this height.
 * @param measure   Rendered width at a candidate average character width.
 * @param minScale,maxScale  Bounds on the distortion, as a multiple of the
 *                  natural aspect. Beyond these the glyphs stop being
 *                  readable, and an overlay nobody can read has not aligned
 *                  anything - so past the bound it stays legible and accepts
 *                  the drift.
 * @param minAvgPx  An ABSOLUTE floor, in pixels, under the same rule. A
 *                  relative bound alone does not protect small text: 0.55x of
 *                  a 40px headline glyph is still 22px and perfectly legible,
 *                  while 0.55x of an 11px furigana glyph is six pixels of
 *                  mush. Ratios do not describe legibility at the bottom of
 *                  the range; pixels do.
 * @return an lfWidth to pass to CreateFont, or 0 to keep the natural aspect.
 */
int fitFontWidth(int boxW, int natural, int naturalAvg, const MeasureAtWidth &measure, float minScale = 0.55f,
                 float maxScale = 1.8f, int minAvgPx = 6);
} // namespace PopupText
