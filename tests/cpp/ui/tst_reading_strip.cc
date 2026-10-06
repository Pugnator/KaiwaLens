/**
 * @file tst_reading_strip.cc
 * @brief Where the strip goes, how it wraps, and what it records (spec 022).
 *
 * kaiwa_app has no GUI test harness, so these are the tests FR-014 is
 * satisfied by. Every acceptance scenario in US1 that is about geometry is
 * here; what is NOT here, and is written down as the accepted gap in the
 * plan's Complexity Tracking table, is whether the pixels match the model.
 */
#include "reading_strip.hh"

#include <cstdint>
#include <gtest/gtest.h>

using KaiwaUI::Familiarity;
using KaiwaUI::FamiliarityRule;
using KaiwaUI::TranslationLine;
using namespace KaiwaUI::Strip;

namespace
{
/// A 1920x1080 screen and a subtitle band across its lower third.
constexpr Rect kScreen{0.0f, 0.0f, 1920.0f, 1080.0f};
constexpr Rect kDesired{0.0f, 0.0f, 900.0f, 120.0f};

bool intersects(const Rect &a, const Rect &b)
{
    return a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

bool insideScreen(const Rect &r, const Rect &screen)
{
    return r.x >= screen.x && r.y >= screen.y && r.x + r.w <= screen.x + screen.w && r.y + r.h <= screen.y + screen.h;
}

Token word(const std::string &surface, const std::string &reading, uint32_t entryId)
{
    Token t;
    t.surface = surface;
    t.reading = reading;
    t.entryId = entryId;
    return t;
}
} // namespace

/* ── Placement ─────────────────────────────────────────────────────────── */

TEST(StripPlacement, SitsBelowTheRegionWhenThereIsRoom)
{
    const Rect region{400.0f, 700.0f, 1100.0f, 90.0f};
    const auto p = placeStrip(region, kScreen, kDesired);
    EXPECT_EQ(p.side, Side::Below);
    EXPECT_GE(p.rect.y, region.y + region.h);
    EXPECT_FALSE(intersects(p.rect, region));
    EXPECT_TRUE(insideScreen(p.rect, kScreen));
}

TEST(StripPlacement, GoesAboveWhenTheRegionSitsAtTheBottomEdge)
{
    // US1 scenario 4: the common case for subtitles, and the one a naive
    // "always below" implementation gets wrong by drawing off screen.
    const Rect region{400.0f, 990.0f, 1100.0f, 90.0f};
    const auto p = placeStrip(region, kScreen, kDesired);
    EXPECT_EQ(p.side, Side::Above);
    EXPECT_LE(p.rect.y + p.rect.h, region.y);
    EXPECT_FALSE(intersects(p.rect, region));
    EXPECT_TRUE(insideScreen(p.rect, kScreen));
}

TEST(StripPlacement, NeverCoversTheRegionItReads)
{
    // Sweep the region down the screen: at no height may the strip overlap it
    // (US1 scenario 1). This is the assertion the whole feature rests on.
    for (int32_t step = 0; step <= 24; ++step)
    {
        const float y = 40.0f * static_cast<float>(step); // 0, 40, ... 960
        const Rect region{300.0f, y, 1200.0f, 120.0f};
        const auto p = placeStrip(region, kScreen, kDesired);
        EXPECT_FALSE(intersects(p.rect, region)) << "overlaps at region y=" << y;
        EXPECT_TRUE(insideScreen(p.rect, kScreen)) << "off screen at region y=" << y;
    }
}

TEST(StripPlacement, StaysOnScreenForARegionAtEitherEdge)
{
    const Rect farLeft{0.0f, 500.0f, 200.0f, 80.0f};
    const Rect farRight{1720.0f, 500.0f, 200.0f, 80.0f};
    EXPECT_TRUE(insideScreen(placeStrip(farLeft, kScreen, kDesired).rect, kScreen));
    EXPECT_TRUE(insideScreen(placeStrip(farRight, kScreen, kDesired).rect, kScreen));
}

TEST(StripPlacement, NeverTallerThanTheAllowedFraction)
{
    // The spec's "never more than the bottom fifth" for a whole-screen region.
    const Rect tall{0.0f, 0.0f, 1920.0f, 200.0f};
    const Rect huge{0.0f, 0.0f, 1900.0f, 900.0f};
    const auto p = placeStrip(tall, kScreen, huge, 0.20f);
    EXPECT_LE(p.rect.h, kScreen.h * 0.20f + 0.5f);
}

TEST(StripPlacement, DegenerateInputsClampRatherThanCrash)
{
    // A subtitle at an odd moment must not be able to take the app down.
    const Rect nothing{0.0f, 0.0f, 0.0f, 0.0f};
    EXPECT_NO_THROW((void)placeStrip(nothing, nothing, nothing));
    const auto p = placeStrip(kScreen, kScreen, kDesired); // region == whole screen
    EXPECT_TRUE(insideScreen(p.rect, kScreen));
}

/* ── Wrapping ──────────────────────────────────────────────────────────── */

TEST(StripWrap, OneRowWhenTheLineFits)
{
    const auto rows = wrapTokens({100.0f, 120.0f, 80.0f}, 900.0f);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].firstToken, 0u);
    EXPECT_EQ(rows[0].endToken, 3u);
}

TEST(StripWrap, WrapsToASecondRowRatherThanShrinking)
{
    // US1 scenario 5. The function returns rows and never a scale: there is
    // no way for it to answer "make the text smaller", which is the point.
    const auto rows = wrapTokens({400.0f, 400.0f, 400.0f}, 900.0f);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].endToken, 2u);
    EXPECT_EQ(rows[1].firstToken, 2u);
}

TEST(StripWrap, NoRowIsWiderThanTheStrip)
{
    const std::vector<float> widths(20, 100.0f);
    for (const auto &row : wrapTokens(widths, 450.0f, 4))
    {
        EXPECT_LE(row.width, 450.0f);
    }
}

TEST(StripWrap, ATokenWiderThanTheStripStillGetsARow)
{
    // Dropping it would hide a word from the learner entirely.
    const auto rows = wrapTokens({2000.0f}, 900.0f);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].endToken, 1u);
}

TEST(StripWrap, StopsAtTheRowLimitInsteadOfGrowing)
{
    const std::vector<float> widths(30, 300.0f);
    const auto rows = wrapTokens(widths, 900.0f, 2);
    EXPECT_EQ(rows.size(), 2u);
}

TEST(StripWrap, EmptyInputIsEmptyOutput)
{
    EXPECT_TRUE(wrapTokens({}, 900.0f).empty());
}

/* ── The model, and its log line ───────────────────────────────────────── */

TEST(StripModel, ColoursEachWordFromItsOwnHistory)
{
    std::vector<Token> tokens{word("今日", "きょう", 1), word("天気", "てんき", 2), word("ね", "", 3)};
    const auto days = [](const std::string &s) { return s == "今日" ? 9 : (s == "天気" ? 2 : 0); };
    const auto saved = [](const std::string &) { return false; };

    const auto line = buildLine("今日は天気ですね", tokens, FamiliarityRule{2, 5}, days, saved, TranslationLine{});
    ASSERT_EQ(line.tokens.size(), 3u);
    EXPECT_EQ(line.tokens[0].familiarity, Familiarity::Known);
    EXPECT_EQ(line.tokens[1].familiarity, Familiarity::Learning);
    EXPECT_EQ(line.tokens[2].familiarity, Familiarity::New);
    // The count travels with the state, so the log can separate a wrong rule
    // from a wrong count.
    EXPECT_EQ(line.tokens[0].distinctDays, 9);
}

TEST(StripModel, AWordTheDictionaryDoesNotKnowGetsNoReadingAndIsNew)
{
    std::vector<Token> tokens{word("ゾルゲ", "invented", 0)};
    const auto days = [](const std::string &) { return 99; };
    const auto line = buildLine("ゾルゲ", tokens, FamiliarityRule{}, days, nullptr, TranslationLine{});
    ASSERT_EQ(line.tokens.size(), 1u);
    EXPECT_TRUE(line.tokens[0].reading.empty()) << "a reading for an unknown word would be a guess on screen";
    EXPECT_EQ(line.tokens[0].familiarity, Familiarity::New);
    EXPECT_EQ(line.tokens[0].distinctDays, 0);
}

TEST(StripModel, ALineWithNoWordsKeepsItsTextAndSaysSo)
{
    // A menu, a logo, a line of Latin text. Not an error - the strip shows the
    // raw text and states that nothing was recognised (spec edge case).
    const auto line = buildLine("MENU 1998", {}, FamiliarityRule{}, nullptr, nullptr, TranslationLine{});
    EXPECT_EQ(line.text, "MENU 1998");
    EXPECT_TRUE(line.tokens.empty());
    EXPECT_TRUE(line.noWordsRecognised);
}

TEST(StripModel, TheLogLineCarriesTheInputsNotOnlyTheOutcome)
{
    // FR-012 / SC-003 / constitution II: "that word should not be blue" must
    // be reproducible from the log alone.
    std::vector<Token> tokens{word("天気", "てんき", 2)};
    const auto days = [](const std::string &) { return 3; };
    const auto line = buildLine("天気ですね", tokens, FamiliarityRule{2, 5}, days, nullptr, TranslationLine{});

    Placement p;
    p.side = Side::Above;
    p.rowCount = 2;
    const std::string log = renderLogLine(line, p);

    EXPECT_NE(log.find("天気ですね"), std::string::npos) << log;
    EXPECT_NE(log.find("てんき"), std::string::npos) << log;
    EXPECT_NE(log.find("learning"), std::string::npos) << log;
    EXPECT_NE(log.find("3d"), std::string::npos) << "the count behind the colour is missing: " << log;
    EXPECT_NE(log.find("side=above"), std::string::npos) << log;
    EXPECT_NE(log.find("rows=2"), std::string::npos) << log;
}

TEST(StripModel, TheLogNamesTheTranslationSourceOrItsAbsence)
{
    const auto bare = buildLine("天気", {}, FamiliarityRule{}, nullptr, nullptr, TranslationLine{});
    EXPECT_NE(renderLogLine(bare, Placement{}).find("no source"), std::string::npos);

    TranslationLine t;
    t.source = KaiwaUI::TranslationSourceKind::Corpus;
    t.sourceName = "example sentence corpus";
    t.text = "Nice weather.";
    const auto named = buildLine("天気", {}, FamiliarityRule{}, nullptr, nullptr, t);
    EXPECT_NE(renderLogLine(named, Placement{}).find("example sentence corpus"), std::string::npos);
}

// ── Spec 036: the words at the size they were read at ────────────────────
// A font whose ink is 0.8 of its size: 40 px glyphs ask for size 50.
TEST(StripWordSize, TheSourcesGlyphsSetIt)
{
    EXPECT_FLOAT_EQ(wordSize(40.0f, 0.8f, 42.0f), 50.0f);
}

TEST(StripWordSize, NothingMeasuredKeepsTheStripsSize)
{
    EXPECT_FLOAT_EQ(wordSize(0.0f, 0.8f, 42.0f), 42.0f);
    EXPECT_FLOAT_EQ(wordSize(40.0f, 0.0f, 42.0f), 42.0f);
}

TEST(StripWordSize, HeldBetweenReadableAndFitting)
{
    // Tiny subtitles: no smaller than half the strip's own size.
    EXPECT_FLOAT_EQ(wordSize(8.0f, 0.8f, 42.0f), 21.0f);
    // A title card: no larger than three times it.
    EXPECT_FLOAT_EQ(wordSize(400.0f, 0.8f, 42.0f), 126.0f);
}
