/**
 * @file tst_furigana_layout.cc
 * @brief Ruby layout arithmetic (issue #289 §3).
 *
 * No GL context and no ImGui: the layout takes a measuring function, so a stub
 * that charges a fixed width per codepoint makes every position exactly
 * predictable. What is being pinned is the geometry — segments never overlap,
 * a wide reading widens its column instead of colliding with the next one, and
 * both strings sit centred so the ruby is over the characters it belongs to.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "furigana_layout.hh"
#include "nihongo/furigana.hh"

#include <string>
#include <vector>

namespace
{
using KaiwaUI::layoutFurigana;
using KaiwaUI::RubyLayout;
using Nihongo::distributeFurigana;
using Nihongo::FuriganaSegment;

constexpr float kCharWidth = 10.0f;
constexpr float kRubyScale = 0.5f;
constexpr float kLineGap = 2.0f;
constexpr float kBaseHeight = 20.0f;

/// Ten pixels per codepoint at full scale, scaled proportionally. Deliberately
/// crude — the point is that every expected number can be worked out by hand.
float measure(const std::string &text, float scale)
{
    std::size_t codepoints = 0;
    for (const char raw : text)
    {
        const auto c = static_cast<uint8_t>(raw);
        if ((c & 0xC0) != 0x80)
        {
            ++codepoints;
        }
    }
    return static_cast<float>(codepoints) * kCharWidth * scale;
}

RubyLayout layout(const std::vector<FuriganaSegment> &segments)
{
    return layoutFurigana(segments, measure, kRubyScale, kLineGap, kBaseHeight);
}

TEST(FuriganaLayout, EmptyInputProducesNothing)
{
    const auto result = layout({});
    EXPECT_TRUE(result.segments.empty());
    EXPECT_FLOAT_EQ(result.width, 0.0f);
    EXPECT_FLOAT_EQ(result.height, 0.0f);
}

TEST(FuriganaLayout, PlacesRubyOverItsOwnKanji)
{
    // 食[た]べる — 食 is 10 wide, its ruby た is 5 at half scale, so the column
    // is 10 and the ruby is centred within it at 2.5.
    const auto result = layout(distributeFurigana("食べる", "たべる"));
    ASSERT_EQ(result.segments.size(), 2u);

    EXPECT_EQ(result.segments[0].base, "食");
    EXPECT_EQ(result.segments[0].ruby, "た");
    EXPECT_FLOAT_EQ(result.segments[0].baseX, 0.0f);
    EXPECT_FLOAT_EQ(result.segments[0].rubyX, 2.5f);
    EXPECT_FLOAT_EQ(result.segments[0].advance, 10.0f);

    EXPECT_EQ(result.segments[1].base, "べる");
    EXPECT_TRUE(result.segments[1].ruby.empty());
    EXPECT_FLOAT_EQ(result.segments[1].baseX, 10.0f);
    EXPECT_FLOAT_EQ(result.segments[1].advance, 20.0f);

    EXPECT_FLOAT_EQ(result.width, 30.0f);
}

TEST(FuriganaLayout, AWideReadingWidensItsColumnInsteadOfOverlapping)
{
    // 日本語[にほんご]: base 30 wide, ruby 4 kana at half scale = 20. The base
    // is wider, so the column stays 30 — but the reverse case is the one that
    // matters, so it is tested explicitly below.
    const auto wide = layout(distributeFurigana("日本語", "にほんご"));
    ASSERT_EQ(wide.segments.size(), 1u);
    EXPECT_FLOAT_EQ(wide.segments[0].advance, 30.0f);

    // One kanji with a long reading: 承[うけたまわ] — base 10, ruby 5 kana at
    // half scale = 25. The column must grow to 25, or the ruby would run into
    // whatever follows.
    const std::vector<FuriganaSegment> segments = {FuriganaSegment{"承", "うけたまわ"}, FuriganaSegment{"る", ""}};
    const auto result = layout(segments);
    ASSERT_EQ(result.segments.size(), 2u);
    EXPECT_FLOAT_EQ(result.segments[0].advance, 25.0f) << "column must widen to fit the ruby";
    EXPECT_FLOAT_EQ(result.segments[0].rubyX, 0.0f);
    EXPECT_FLOAT_EQ(result.segments[0].baseX, 7.5f) << "the kanji centres under its reading";
    EXPECT_FLOAT_EQ(result.segments[1].baseX, 25.0f) << "the next segment starts after the widened column";
}

TEST(FuriganaLayout, SegmentsNeverOverlap)
{
    // The invariant that makes this safe to draw: each segment starts at or
    // after the end of the one before it.
    const std::vector<std::pair<std::string, std::string>> words = {
        {"食べる", "たべる"},   {"取り出す", "とりだす"}, {"お茶", "おちゃ"},
        {"日本語", "にほんご"}, {"大人", "おとな"},       {"たべる", "たべる"},
    };

    for (const auto &[surface, reading] : words)
    {
        SCOPED_TRACE(surface);
        const auto result = layout(distributeFurigana(surface, reading));
        float previousEnd = 0.0f;
        for (const auto &segment : result.segments)
        {
            EXPECT_GE(segment.baseX, previousEnd - 0.001f) << "base overlaps the previous column";
            EXPECT_GE(segment.rubyX, previousEnd - 0.001f) << "ruby overlaps the previous column";
            previousEnd += segment.advance;
        }
        EXPECT_FLOAT_EQ(result.width, previousEnd);
    }
}

TEST(FuriganaLayout, WidthIsTheSumOfAdvances)
{
    const auto result = layout(distributeFurigana("取り出す", "とりだす"));
    float total = 0.0f;
    for (const auto &segment : result.segments)
    {
        total += segment.advance;
    }
    EXPECT_FLOAT_EQ(result.width, total);
}

TEST(FuriganaLayout, HeightIsReservedEvenWithoutAnyRuby)
{
    // A kana-only word must occupy the same height as one with ruby, or rows
    // in a list jump vertically depending on whether they contain kanji.
    const auto withRuby = layout(distributeFurigana("食べる", "たべる"));
    const auto withoutRuby = layout(distributeFurigana("たべる", "たべる"));
    EXPECT_FLOAT_EQ(withRuby.height, withoutRuby.height);
    EXPECT_GT(withoutRuby.height, kBaseHeight);
}

TEST(FuriganaLayout, SurvivesAMissingMeasureFunction)
{
    // Defensive: a null std::function would otherwise be called.
    const auto result =
        layoutFurigana(distributeFurigana("食べる", "たべる"), nullptr, kRubyScale, kLineGap, kBaseHeight);
    EXPECT_TRUE(result.segments.empty());
}
} // anonymous namespace
