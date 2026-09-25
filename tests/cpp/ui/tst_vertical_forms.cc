/**
 * @file tst_vertical_forms.cc
 * @brief The table of glyphs that change in vertical writing (spec 025, T007).
 *
 * The spec's SC-002 names the minimum set; each is here with the class it
 * must have. The classes follow from what the font can give by codepoint
 * (tools/check_vertical_forms.py holds the table against the font file):
 * a presentation form where Unicode has one, a quarter turn where it has
 * none, an offset for small kana.
 */

#include <gtest/gtest.h>

#include "jtext/vertical_forms.hpp"

#include <cstdint>
#include <vector>

namespace
{
using JText::VerticalForm;
using JText::verticalForm;

TEST(VerticalForms, BracketsAndPunctuationSubstituteTheirPresentationForms)
{
    struct Case
    {
        uint32_t codepoint;
        uint32_t expected;
    };
    const std::vector<Case> cases = {
        {0x300C, 0xFE41}, // 「
        {0x300D, 0xFE42}, // 」
        {0x300E, 0xFE43}, // 『
        {0x300F, 0xFE44}, // 』
        {0xFF08, 0xFE35}, // （
        {0xFF09, 0xFE36}, // ）
        {0xFF3B, 0xFE47}, // ［
        {0xFF3D, 0xFE48}, // ］
        {0xFF5B, 0xFE37}, // ｛
        {0xFF5D, 0xFE38}, // ｝
        {0x3008, 0xFE3F}, // 〈
        {0x3009, 0xFE40}, // 〉
        {0x300A, 0xFE3D}, // 《
        {0x300B, 0xFE3E}, // 》
        {0x3010, 0xFE3B}, // 【
        {0x3011, 0xFE3C}, // 】
        {0x3014, 0xFE39}, // 〔
        {0x3015, 0xFE3A}, // 〕
        {0x3001, 0xFE11}, // 、
        {0x3002, 0xFE12}, // 。
        {0x2026, 0xFE19}, // …
        {0x2025, 0xFE30}, // ‥
        {0x2014, 0xFE31}, // —
        {0x2013, 0xFE32}, // –
    };
    for (const Case &c : cases)
    {
        const auto entry = verticalForm(c.codepoint);
        EXPECT_EQ(entry.form, VerticalForm::Substitute) << std::hex << c.codepoint;
        EXPECT_EQ(entry.substitute, c.expected) << std::hex << c.codepoint;
    }
}

TEST(VerticalForms, TheMarksWithoutAFormRotate)
{
    for (const uint32_t cp : {0x30FCu, 0x301Cu, 0xFF5Eu, 0x2010u, 0xFF70u}) // ー 〜 ～ ‐ ｰ
    {
        EXPECT_EQ(verticalForm(cp).form, VerticalForm::Rotate) << std::hex << cp;
        EXPECT_EQ(verticalForm(cp).substitute, 0u);
    }
}

TEST(VerticalForms, SmallKanaOffset)
{
    const std::vector<uint32_t> small = {
        0x3041, 0x3043, 0x3045, 0x3047, 0x3049, 0x3063, 0x3083, 0x3085, 0x3087, 0x308E, // ぁぃぅぇぉっゃゅょゎ
        0x30A1, 0x30A3, 0x30A5, 0x30A7, 0x30A9, 0x30C3, 0x30E3, 0x30E5, 0x30E7, 0x30EE, // ァィゥェォッャュョヮ
        0x30F5, 0x30F6,                                                                 // ヵヶ
    };
    EXPECT_EQ(small.size(), 22u);
    for (const uint32_t cp : small)
    {
        EXPECT_EQ(verticalForm(cp).form, VerticalForm::Offset) << std::hex << cp;
    }
    EXPECT_GT(JText::kSmallKanaOffset, 0.0f);
}

TEST(VerticalForms, TheAlreadyVerticalAreListedAsKept)
{
    EXPECT_EQ(verticalForm(0xFF5C).form, VerticalForm::Keep); // ｜
    EXPECT_EQ(verticalForm(0x30FB).form, VerticalForm::Keep); // ・
}

TEST(VerticalForms, EverythingElseIsNone)
{
    for (const uint32_t cp : {0x6F22u, 0x3042u, 0x30A2u, 0x0041u, 0x0020u, 0x3042u}) // 漢 あ ア A space
    {
        EXPECT_EQ(verticalForm(cp).form, VerticalForm::None) << std::hex << cp;
    }
}

} // namespace
