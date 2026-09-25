/**
 * @file vertical_forms.cc
 * @brief The table of glyphs that change in vertical writing (spec 025, T009).
 *
 * Three classes, from what the font can and cannot give through a codepoint:
 *
 * - Substitute: Unicode has a vertical presentation form for it (U+FE10-FE19,
 *   U+FE30-FE4F) and NotoSansJP has every one of them - checked against the
 *   font file by tools/check_vertical_forms.py, whose report is kept in
 *   tests/data/jtext/vertical-forms-check.txt.
 * - Rotate: no such codepoint exists (the long-vowel mark, the wave dash, the
 *   hyphen); the horizontal glyph is turned a quarter turn clockwise.
 * - Offset: small kana keep their glyph and move up and to the right within
 *   the cell, as printed Japanese places them.
 *
 * Kept sorted by codepoint; the lookup is a binary search.
 */

#include "vertical_forms.hpp"

#include <algorithm>
#include <cstddef>

namespace JText
{
namespace
{

struct Row
{
    uint32_t codepoint;
    VerticalForm form;
    uint32_t substitute;
};

constexpr Row kTable[] = {
    {0x2010, VerticalForm::Rotate, 0},          // ‐ hyphen
    {0x2013, VerticalForm::Substitute, 0xFE32}, // – en dash → ︲
    {0x2014, VerticalForm::Substitute, 0xFE31}, // — em dash → ︱
    {0x2015, VerticalForm::Rotate, 0},          // ― horizontal bar
    {0x2025, VerticalForm::Substitute, 0xFE30}, // ‥ two-dot leader → ︰
    {0x2026, VerticalForm::Substitute, 0xFE19}, // … ellipsis → ︙
    {0x3001, VerticalForm::Substitute, 0xFE11}, // 、 → ︑
    {0x3002, VerticalForm::Substitute, 0xFE12}, // 。 → ︒
    {0x3008, VerticalForm::Substitute, 0xFE3F}, // 〈 → ︿
    {0x3009, VerticalForm::Substitute, 0xFE40}, // 〉 → ﹀
    {0x300A, VerticalForm::Substitute, 0xFE3D}, // 《 → ︽
    {0x300B, VerticalForm::Substitute, 0xFE3E}, // 》 → ︾
    {0x300C, VerticalForm::Substitute, 0xFE41}, // 「 → ﹁
    {0x300D, VerticalForm::Substitute, 0xFE42}, // 」 → ﹂
    {0x300E, VerticalForm::Substitute, 0xFE43}, // 『 → ﹃
    {0x300F, VerticalForm::Substitute, 0xFE44}, // 』 → ﹄
    {0x3010, VerticalForm::Substitute, 0xFE3B}, // 【 → ︻
    {0x3011, VerticalForm::Substitute, 0xFE3C}, // 】 → ︼
    {0x3014, VerticalForm::Substitute, 0xFE39}, // 〔 → ︹
    {0x3015, VerticalForm::Substitute, 0xFE3A}, // 〕 → ︺
    {0x3016, VerticalForm::Substitute, 0xFE17}, // 〖 → ︗
    {0x3017, VerticalForm::Substitute, 0xFE18}, // 〗 → ︘
    {0x301C, VerticalForm::Rotate, 0},          // 〜 wave dash
    {0x3041, VerticalForm::Offset, 0},          // ぁ
    {0x3043, VerticalForm::Offset, 0},          // ぃ
    {0x3045, VerticalForm::Offset, 0},          // ぅ
    {0x3047, VerticalForm::Offset, 0},          // ぇ
    {0x3049, VerticalForm::Offset, 0},          // ぉ
    {0x3063, VerticalForm::Offset, 0},          // っ
    {0x3083, VerticalForm::Offset, 0},          // ゃ
    {0x3085, VerticalForm::Offset, 0},          // ゅ
    {0x3087, VerticalForm::Offset, 0},          // ょ
    {0x308E, VerticalForm::Offset, 0},          // ゎ
    {0x3095, VerticalForm::Offset, 0},          // ゕ
    {0x3096, VerticalForm::Offset, 0},          // ゖ
    {0x30A1, VerticalForm::Offset, 0},          // ァ
    {0x30A3, VerticalForm::Offset, 0},          // ィ
    {0x30A5, VerticalForm::Offset, 0},          // ゥ
    {0x30A7, VerticalForm::Offset, 0},          // ェ
    {0x30A9, VerticalForm::Offset, 0},          // ォ
    {0x30C3, VerticalForm::Offset, 0},          // ッ
    {0x30E3, VerticalForm::Offset, 0},          // ャ
    {0x30E5, VerticalForm::Offset, 0},          // ュ
    {0x30E7, VerticalForm::Offset, 0},          // ョ
    {0x30EE, VerticalForm::Offset, 0},          // ヮ
    {0x30F5, VerticalForm::Offset, 0},          // ヵ
    {0x30F6, VerticalForm::Offset, 0},          // ヶ
    {0x30FB, VerticalForm::Keep, 0},            // ・ middle dot
    {0x30FC, VerticalForm::Rotate, 0},          // ー long-vowel mark
    {0xFF01, VerticalForm::Substitute, 0xFE15}, // ！ → ︕
    {0xFF08, VerticalForm::Substitute, 0xFE35}, // （ → ︵
    {0xFF09, VerticalForm::Substitute, 0xFE36}, // ） → ︶
    {0xFF0C, VerticalForm::Substitute, 0xFE10}, // ， → ︐
    {0xFF1A, VerticalForm::Substitute, 0xFE13}, // ： → ︓
    {0xFF1B, VerticalForm::Substitute, 0xFE14}, // ； → ︔
    {0xFF1F, VerticalForm::Substitute, 0xFE16}, // ？ → ︖
    {0xFF3B, VerticalForm::Substitute, 0xFE47}, // ［ → ﹇
    {0xFF3D, VerticalForm::Substitute, 0xFE48}, // ］ → ﹈
    {0xFF3F, VerticalForm::Substitute, 0xFE33}, // ＿ → ︳
    {0xFF5B, VerticalForm::Substitute, 0xFE37}, // ｛ → ︷
    {0xFF5C, VerticalForm::Keep, 0},            // ｜ already vertical
    {0xFF5D, VerticalForm::Substitute, 0xFE38}, // ｝ → ︸
    {0xFF5E, VerticalForm::Rotate, 0},          // ～ full-width tilde (same glyph as 〜)
    {0xFF70, VerticalForm::Rotate, 0},          // ｰ half-width long-vowel mark
};

constexpr std::size_t kRows = sizeof(kTable) / sizeof(kTable[0]);

constexpr bool sorted()
{
    for (std::size_t i = 1; i < kRows; ++i)
    {
        if (kTable[i - 1].codepoint >= kTable[i].codepoint)
        {
            return false;
        }
    }
    return true;
}
static_assert(sorted(), "vertical_forms: the table must be sorted by codepoint");

} // namespace

VerticalFormEntry verticalForm(uint32_t codepoint)
{
    const Row *end = kTable + kRows;
    const Row *it =
        std::lower_bound(kTable, end, codepoint, [](const Row &row, uint32_t cp) { return row.codepoint < cp; });
    if (it == end || it->codepoint != codepoint)
    {
        return {};
    }
    return {it->form, it->substitute};
}

} // namespace JText
