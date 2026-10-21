/**
 * @file tst_lens_layout.cc
 * @brief Where Lens Mode's marks go over the screen's text (spec 068, R6),
 * and the hover rest that opens a card with no key (D3, R4).
 */

#include <gtest/gtest.h>

#include "screen_text/lens_layout.hh"
#include "screen_text/lookup_gesture.hh"
#include "screen_text/text_cache.hh"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

using namespace Kaiwa::ScreenText;
using namespace std::chrono_literals;
using Clock = std::chrono::steady_clock;

namespace
{

const Rect kMonitor{0, 0, 1920, 1080};

/// A row of @p chars characters, each 40 units wide, glyphs 32 tall in a 48
/// tall box (the detector pads it), at (x, y).
CacheLine row(uint64_t id, int32_t x, int32_t y, const std::string &text, std::size_t chars)
{
    CacheLine l;
    l.id = id;
    l.text = text;
    l.bounds = {x, y, static_cast<int32_t>(40 * chars), 48};
    l.glyphSize = 32.0f;
    l.state = LineState::Current;
    return l;
}

/// 日本語を勉強する: 日本語 (3) を (1) 勉強 (2) する (2) = 8 characters.
const std::string kText = "\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E\xE3\x82\x92\xE5\x8B\x89\xE5\xBC\xB7\xE3\x81\x99\xE3"
                          "\x82\x8B";

AnnotatedLine annotated(uint64_t id)
{
    AnnotatedLine a;
    a.lineId = id;
    a.text = kText;
    WordMark nihongo{
        0, 3, 1001, {{0, 2, "\xE3\x81\xAB\xE3\x81\xBB\xE3\x82\x93"}, {2, 3, "\xE3\x81\x94"}}, WordKnown::Known, "Noun"};
    WordMark wo{3, 4, 2002, {}, WordKnown::Known, "Particle"};
    WordMark benkyou{
        4, 6, 3003, {{4, 6, "\xE3\x81\xB9\xE3\x82\x93\xE3\x81\x8D\xE3\x82\x87\xE3\x81\x86"}}, WordKnown::New, "Noun"};
    WordMark suru{6, 8, 4004, {}, WordKnown::Learning, "Verb"};
    a.words = {nihongo, wo, benkyou, suru};
    a.patterns = {{4, 8, "suru-verb", "\xEF\xBD\x9E\xE3\x81\x99\xE3\x82\x8B (do)"}};
    return a;
}

std::vector<DrawnMark> ofKind(const LensFrame &f, MarkKind kind)
{
    std::vector<DrawnMark> out;
    for (const DrawnMark &m : f.marks)
    {
        if (m.kind == kind)
        {
            out.push_back(m);
        }
    }
    return out;
}

} // namespace

TEST(LensPlace, ReadingCentredOnItsKanjiRun)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    const LensFrame f = layoutLens(kMonitor, {&line}, ann, LayerChoice{});
    const auto readings = ofKind(f, MarkKind::Reading);
    ASSERT_EQ(readings.size(), 3u); // にほん over 日本, ご over 語, べんきょう over 勉強

    // にほん: over the first two characters, 100..180.
    EXPECT_FLOAT_EQ(readings[0].x0, 100.0f);
    EXPECT_FLOAT_EQ(readings[0].x1, 180.0f);
    // べんきょう: over characters 4 and 5, 260..340.
    EXPECT_FLOAT_EQ(readings[2].x0, 260.0f);
    EXPECT_FLOAT_EQ(readings[2].x1, 340.0f);
    // Half the glyph size, above the glyphs (which start at 400 + 8).
    EXPECT_FLOAT_EQ(readings[0].size, 16.0f);
    EXPECT_LE(readings[0].y1, 408.0f);
}

TEST(LensPlace, NoMarkOverItsOwnGlyphs)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    LayerChoice all;
    all.grammar = true;
    const LensFrame f = layoutLens(kMonitor, {&line}, ann, all);
    const auto [g0, g1] = glyphBand(line);
    ASSERT_FALSE(f.marks.empty());
    for (const DrawnMark &m : f.marks)
    {
        // Nothing overlaps the band the glyphs are drawn in.
        EXPECT_TRUE(m.y1 <= g0 || m.y0 >= g1) << "a mark at " << m.y0 << ".." << m.y1 << " covers the glyphs";
    }
}

TEST(LensPlace, TightLinesDropTheirReadings)
{
    // Two lines whose glyphs are 6 units apart: no room for a reading over
    // the lower one, so it gets none, rather than one over the line above.
    const CacheLine upper = row(1, 100, 400, kText, 8);
    const CacheLine lower = row(2, 100, 400 + 38, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{1, annotated(1)}, {2, annotated(2)}};
    const LensFrame f = layoutLens(kMonitor, {&upper, &lower}, ann, LayerChoice{});
    const auto [u0, u1] = glyphBand(upper);
    for (const DrawnMark &m : ofKind(f, MarkKind::Reading))
    {
        EXPECT_TRUE(m.y1 <= u0 || m.y0 >= u1) << "a reading over the upper line's glyphs";
    }
    std::size_t lowerReadings = 0;
    for (const DrawnMark &m : ofKind(f, MarkKind::Reading))
    {
        lowerReadings += m.y0 >= u1 ? 1 : 0;
    }
    EXPECT_EQ(lowerReadings, 0u);
}

TEST(LensPlace, UnderlinesClearTheGlyphs)
{
    // The measured band leaves out the lowest strokes: the underline keeps a
    // gap of about a tenth of the glyphs below it (the Mac trial, 2026-10-21).
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    const auto [g0, g1] = glyphBand(line);
    for (const DrawnMark &m : ofKind(layoutLens(kMonitor, {&line}, ann, LayerChoice{}), MarkKind::Underline))
    {
        EXPECT_GE(m.y0, g1 + 3.0f);
    }
}

TEST(LensPlace, ARetinaScreenKeepsReadingsTooSmallInDesktopUnits)
{
    // 8 units between the lines: a reading 6.4 units tall. Unreadable where a
    // unit is a pixel; 12.7 pixels, and kept, where a unit is two (a Retina
    // Mac).
    const CacheLine upper = row(1, 100, 400, kText, 8);
    const CacheLine lower = row(2, 100, 400 + 40, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{1, annotated(1)}, {2, annotated(2)}};
    const auto [u0, u1] = glyphBand(upper);
    const auto lowerReadings = [&](float pixelsPerUnit)
    {
        LensMetrics metrics;
        metrics.pixelsPerUnit = pixelsPerUnit;
        std::size_t n = 0;
        for (const DrawnMark &m :
             ofKind(layoutLens(kMonitor, {&upper, &lower}, ann, LayerChoice{}, 0, 0, metrics), MarkKind::Reading))
        {
            EXPECT_TRUE(m.y1 <= u0 || m.y0 >= u1) << "a reading over the upper line's glyphs";
            n += m.y0 >= u1 ? 1 : 0;
        }
        return n;
    };
    EXPECT_EQ(lowerReadings(1.0f), 0u);
    EXPECT_EQ(lowerReadings(2.0f), 3u);
}

TEST(LensPlace, VerticalReadingBesideTheColumn)
{
    CacheLine column;
    column.id = 3;
    column.text = kText;
    column.vertical = true;
    column.bounds = {500, 100, 48, 320};
    column.glyphSize = 32.0f;
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{3, annotated(3)}};
    const LensFrame f = layoutLens(kMonitor, {&column}, ann, LayerChoice{});
    const auto readings = ofKind(f, MarkKind::Reading);
    ASSERT_FALSE(readings.empty());
    const auto [g0, g1] = glyphBand(column);
    for (const DrawnMark &m : readings)
    {
        EXPECT_TRUE(m.vertical);
        EXPECT_GE(m.x0, g1); // to the right of the column's glyphs
    }
    EXPECT_FLOAT_EQ(readings[0].y0, 100.0f); // 日本 starts the column
}

TEST(LensFollow, StaleLineLosesItsMarksInTheSameStep)
{
    CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    ASSERT_FALSE(layoutLens(kMonitor, {&line}, ann, LayerChoice{}).empty());
    line.state = LineState::Stale;
    EXPECT_TRUE(layoutLens(kMonitor, {&line}, ann, LayerChoice{}).empty());
}

TEST(LensFollow, ALineReplacedWithOtherTextIsNotMarkedFromTheOldOne)
{
    CacheLine line = row(7, 100, 400, "\xE5\x88\xA5", 1); // another text under the same id
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    EXPECT_TRUE(layoutLens(kMonitor, {&line}, ann, LayerChoice{}).empty());
}

TEST(LensLayers, OffLayerIsNotDrawn)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    LayerChoice noFurigana;
    noFurigana.furigana = false;
    const LensFrame f = layoutLens(kMonitor, {&line}, ann, noFurigana);
    EXPECT_TRUE(ofKind(f, MarkKind::Reading).empty());
    EXPECT_EQ(ofKind(f, MarkKind::Underline).size(), 4u);
    EXPECT_TRUE(ofKind(f, MarkKind::Bracket).empty()); // grammar is off by default

    LayerChoice grammar;
    grammar.grammar = true;
    const LensFrame g = layoutLens(kMonitor, {&line}, ann, grammar);
    ASSERT_EQ(ofKind(g, MarkKind::Bracket).size(), 1u);
    EXPECT_FLOAT_EQ(ofKind(g, MarkKind::Bracket)[0].x0, 260.0f);
}

TEST(LensLayers, HideKnownReadings)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    LayerChoice hide;
    hide.hideKnownReadings = true;
    const auto readings = ofKind(layoutLens(kMonitor, {&line}, ann, hide), MarkKind::Reading);
    ASSERT_EQ(readings.size(), 1u); // 日本語 is known; only 勉強 keeps its reading
    EXPECT_FLOAT_EQ(readings[0].x0, 260.0f);
}

TEST(LensLayers, BoundariesLeaveGapsBetweenWords)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    const auto lines = ofKind(layoutLens(kMonitor, {&line}, ann, LayerChoice{}), MarkKind::Underline);
    ASSERT_EQ(lines.size(), 4u);
    for (std::size_t i = 1; i < lines.size(); ++i)
    {
        EXPECT_LT(lines[i - 1].x1, lines[i].x0) << "words " << i - 1 << " and " << i << " touch";
    }
    EXPECT_EQ(lines[2].tone, Tone::New); // 勉強, coloured by familiarity
}

TEST(LensLayers, HoveredWordShowsItsPartOfSpeech)
{
    const CacheLine line = row(7, 100, 400, kText, 8);
    const std::unordered_map<uint64_t, AnnotatedLine> ann{{7, annotated(7)}};
    LayerChoice grammar;
    grammar.grammar = true;
    const auto labels = ofKind(layoutLens(kMonitor, {&line}, ann, grammar, 7, 6), MarkKind::Label);
    bool verb = false;
    for (const DrawnMark &m : labels)
    {
        verb = verb || m.text == "Verb";
    }
    EXPECT_TRUE(verb);
}

TEST(HoverRest, MovingPointerOpensNoCard)
{
    LookupGesture gesture;
    const auto t0 = Clock::now();
    // A new character every 100 ms for two seconds: never a rest.
    for (uint32_t i = 0; i < 20; ++i)
    {
        EXPECT_FALSE(gesture.update(true, LookupGesture::Target{1, i * 3}, t0 + i * 100ms, LookupGesture::kHoverRest));
    }
}

TEST(HoverRest, RestOpensOneCard)
{
    LookupGesture gesture;
    const auto t0 = Clock::now();
    const LookupGesture::Target on{1, 6};
    EXPECT_FALSE(gesture.update(true, on, t0, LookupGesture::kHoverRest));
    EXPECT_FALSE(gesture.update(true, on, t0 + 300ms, LookupGesture::kHoverRest));
    EXPECT_TRUE(gesture.update(true, on, t0 + 520ms, LookupGesture::kHoverRest));
    EXPECT_FALSE(gesture.update(true, on, t0 + 900ms, LookupGesture::kHoverRest)); // one card per rest
}

TEST(HoverRest, ShiftStillOpensAtOnce)
{
    LookupGesture gesture;
    const auto t0 = Clock::now();
    const LookupGesture::Target on{1, 6};
    EXPECT_FALSE(gesture.update(true, on, t0));
    EXPECT_TRUE(gesture.update(true, on, t0 + 160ms)); // the held-key rest, 150 ms
}
