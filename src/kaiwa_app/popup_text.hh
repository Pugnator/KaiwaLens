/**
 * @file popup_text.hh
 * @brief Text helpers the OCR result popups share with the strip and the
 *        bench: which text is Japanese, the order a reader takes the boxes
 *        in, and UTF-8 conversion.
 *
 * Until spec 025 this also recovered words from caret positions and fitted
 * GDI fonts to boxes, for the RichEdit popups. The popups are JText widgets
 * now and know their words as words, so that half went with them (research
 * R11). Nothing here touches a window or global state
 * (tests/cpp/ui/tst_popup_text.cc).
 */

#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace PopupText
{
/// Number of UTF-8 codepoints in a null-terminated string.
int32_t utf8CharCount(const char *text);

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
    /// Which way its text runs, as the engine decided when it recognised it
    /// (OCRTextResult::vertical, spec 025 R8) - not guessed from the shape.
    bool vertical = false;
};

/// The box around a quad's corners, as the detector reports them.
TextBox boxAround(const std::vector<std::pair<float, float>> &corners);

/**
 * @brief The order a reader takes @p boxes in.
 *
 * The detector returns boxes in the order its contours came out, which is
 * no order at all. Horizontal writing reads rows top to bottom and each row
 * left to right; vertical writing - when the engine read most boxes as
 * vertical (TextBox::vertical) - reads columns RIGHT to left and each column top to
 * bottom. Boxes whose centres lie within the other's extent share a row or
 * column. Everything downstream - the popups, Space stepping through them,
 * the strip's line - takes the boxes in this order, so a two-column
 * vertical subtitle is read as its author wrote it.
 *
 * @return indices into @p boxes, every one exactly once.
 */
std::vector<std::size_t> readingOrder(const std::vector<TextBox> &boxes);

/**
 * @brief Which boxes are the page's own furigana, printed over its kanji.
 *
 * A textbook prints readings over its kanji, and the detector finds each
 * such run as a line of its own: a small box of けんしゅう over 研修, shown
 * as a popup of its own and often misread, the small ゅ lost (けんしう, field
 * report 2026-09-29). A box is furigana when its text is all kana and it
 * sits against a box with kanji in it that is clearly larger: above it in
 * horizontal writing, to its right in vertical, its centre over that box.
 *
 * @param texts The recognised text of each box, in the order of @p boxes.
 * @return One flag per box; all false when the two lists differ in length.
 */
std::vector<bool> printedFurigana(const std::vector<TextBox> &boxes, const std::vector<std::string> &texts);

/// Whether @p utf8 holds any Japanese (isJapaneseChar).
/// A recognised box without any is not what KaiwaLens reads: English UI
/// text, a score, noise. It is not shown at all.
bool hasJapanese(const std::string &utf8);

/// What becomes of one recognised line.
enum class LineVerdict
{
    Shown,
    LowConfidence,   ///< below kMinLineConfidence
    PrintedFurigana, ///< the page's own readings over its kanji (printedFurigana)
    NoJapanese,      ///< English UI text, a score, noise (hasJapanese)
};

/// The engine's confidence below which a line is not shown.
constexpr float kMinLineConfidence = 0.3f;

/**
 * @brief Which recognised lines KaiwaLens shows, and answers a lookup with.
 *
 * A capture's word boxes and the screen text cache ask the same question,
 * so a word looked up from the cache is one a capture of the same place
 * would show (spec 067 FR-011): enough confidence, some Japanese, and not
 * the page's printed furigana while @p hidePrintedFurigana
 * (ocr.hide_printed_furigana).
 *
 * @param boxes, texts, confidences One entry per line, in the same order.
 * @return One verdict per line; every line Shown when the lists differ in length.
 */
std::vector<LineVerdict> judgeLines(const std::vector<TextBox> &boxes, const std::vector<std::string> &texts,
                                    const std::vector<float> &confidences, bool hidePrintedFurigana);
} // namespace PopupText
