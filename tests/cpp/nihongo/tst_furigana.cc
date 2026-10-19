/**
 * @file tst_furigana.cc
 * @brief Surface/reading alignment for ruby text (issue #289 §3).
 *
 * No dictionary required — this is pure string alignment.
 *
 * The interesting assertions are the ones about *failure*. A wrong ruby
 * placement teaches a learner something false; a whole-word reading merely
 * fails to teach them something extra. So every case where alignment cannot be
 * trusted must degrade to the flat display we already had, and these tests pin
 * that as hard as they pin the successes.
 */

#include <gtest/gtest.h>

#include "nihongo/furigana.hh"

#include <array>
#include <string>
#include <vector>

namespace
{
using Nihongo::distributeFurigana;
using Nihongo::distributeFuriganaForDisplay;
using Nihongo::distributeFuriganaInflected;
using Nihongo::FuriganaSegment;

/// Compact spelling of an expected result: {text, furigana} pairs.
using Expected = std::vector<std::pair<std::string, std::string>>;

void expectSegments(const std::vector<FuriganaSegment> &actual, const Expected &expected)
{
    ASSERT_EQ(actual.size(), expected.size()) << [&]
    {
        std::string got;
        for (const auto &s : actual)
        {
            got += "[" + s.text + "|" + s.furigana + "]";
        }
        return "got " + got;
    }();

    for (size_t i = 0; i < expected.size(); ++i)
    {
        EXPECT_EQ(actual[i].text, expected[i].first) << "segment " << i << " text";
        EXPECT_EQ(actual[i].furigana, expected[i].second) << "segment " << i << " furigana";
    }
}

TEST(Furigana, SplitsOkurigana)
{
    // The case the whole feature exists for.
    expectSegments(distributeFurigana("食べる", "たべる"), {{"食", "た"}, {"べる", ""}});
}

TEST(Furigana, HandlesLeadingKana)
{
    expectSegments(distributeFurigana("お茶", "おちゃ"), {{"お", ""}, {"茶", "ちゃ"}});
}

TEST(Furigana, KeepsAdjacentKanjiAsOneGroup)
{
    // Splitting にほんご across 日/本/語 would require knowing each reading,
    // which the dictionary does not provide. One group is honest.
    expectSegments(distributeFurigana("日本語", "にほんご"), {{"日本語", "にほんご"}});
}

TEST(Furigana, SplitsMultipleKanjiRuns)
{
    // 取り出す/とりだす — two kanji runs separated by kana anchors. This is the
    // case that distinguishes real alignment from a whole-word fallback.
    expectSegments(distributeFurigana("取り出す", "とりだす"), {{"取", "と"}, {"り", ""}, {"出", "だ"}, {"す", ""}});
}

TEST(Furigana, KanaOnlySurfaceNeedsNoRuby)
{
    expectSegments(distributeFurigana("たべる", "たべる"), {{"たべる", ""}});
    expectSegments(distributeFurigana("カタカナ", "かたかな"), {{"カタカナ", ""}});
}

TEST(Furigana, KatakanaSurfaceAnchorsAgainstHiraganaReading)
{
    // The surface kana and the reading kana differ in script but must still
    // anchor, or every mixed-script word falls back unnecessarily.
    expectSegments(distributeFurigana("お茶", "オチャ"), {{"お", ""}, {"茶", "チャ"}});
}

TEST(Furigana, IrregularReadingFallsBackToWholeWord)
{
    // 大人/おとな has no per-character correspondence. One kanji run, so it is
    // trivially the whole word — but it must carry the reading, not lose it.
    expectSegments(distributeFurigana("大人", "おとな"), {{"大人", "おとな"}});
}

TEST(Furigana, MismatchedReadingFallsBackRatherThanGuessing)
{
    // The reading does not describe this surface at all. Better to show it
    // flat than to attach あ to 食 and pretend.
    expectSegments(distributeFurigana("食べる", "あべこべ"), {{"食べる", "あべこべ"}});
}

TEST(Furigana, ReadingShorterThanTheKanaItMustCoverFallsBack)
{
    // 取り出す needs reading left over for 出 after the り anchor; a reading
    // that runs out must not produce an empty-furigana kanji segment.
    const auto segments = distributeFurigana("取り出す", "とり");
    ASSERT_FALSE(segments.empty());
    for (const auto &s : segments)
    {
        if (s.text == "出")
        {
            FAIL() << "kanji segment emitted with reading '" << s.furigana << "' from an exhausted reading";
        }
    }
    expectSegments(segments, {{"取り出す", "とり"}});
}

TEST(Furigana, LeftoverReadingFallsBack)
{
    // Every mora must be consumed; a tail means the reading is not this word's.
    expectSegments(distributeFurigana("食べる", "たべるもの"), {{"食べる", "たべるもの"}});
}

TEST(Furigana, EmptyInputs)
{
    EXPECT_TRUE(distributeFurigana("", "たべる").empty());
    expectSegments(distributeFurigana("食べる", ""), {{"食べる", ""}});
    EXPECT_TRUE(distributeFurigana("", "").empty());
}

// ── Inflected forms ──────────────────────────────────────────────────────

TEST(FuriganaInflected, MapsDictionaryReadingOntoAConjugatedSurface)
{
    // The dictionary knows 食べる/たべる; the screen shows 食べました.
    expectSegments(distributeFuriganaInflected("食べました", "食べる", "たべる"),
                   {{"食", "た"}, {"べ", ""}, {"ました", ""}});
}

TEST(FuriganaInflected, UninflectedSurfaceBehavesLikeThePlainCase)
{
    expectSegments(distributeFuriganaInflected("食べる", "食べる", "たべる"), {{"食", "た"}, {"べる", ""}});
}

TEST(FuriganaInflected, HandlesGodanTailChange)
{
    // 書く/かく -> 書いて. The stem 書 covers the kanji, the tail is kana.
    const auto segments = distributeFuriganaInflected("書いて", "書く", "かく");
    ASSERT_FALSE(segments.empty());
    EXPECT_EQ(segments.front().text, "書");
    EXPECT_EQ(segments.front().furigana, "か");

    std::string rebuilt;
    for (const auto &s : segments)
    {
        rebuilt += s.text;
    }
    EXPECT_EQ(rebuilt, "書いて") << "segments must reconstruct the surface exactly";
}

TEST(FuriganaInflected, UnrelatedSurfaceFallsBack)
{
    // No shared stem: attaching た to 飲 would be a fabrication.
    expectSegments(distributeFuriganaInflected("飲みます", "食べる", "たべる"), {{"飲みます", ""}});
}

TEST(FuriganaInflected, SegmentsAlwaysReconstructTheSurface)
{
    // The invariant that makes this safe to render: whatever the alignment
    // decided, concatenating the segments must give back exactly what was on
    // screen. A renderer that drops or duplicates a character is worse than
    // one that shows no ruby.
    const std::vector<std::array<std::string, 3>> cases = {
        {"食べました", "食べる", "たべる"}, {"書いて", "書く", "かく"}, {"取り出した", "取り出す", "とりだす"},
        {"飲みます", "食べる", "たべる"},   {"お茶", "お茶", "おちゃ"}, {"日本語", "日本語", "にほんご"},
        {"たべる", "食べる", "たべる"},     {"大人", "大人", "おとな"},
    };

    for (const auto &c : cases)
    {
        const auto segments = distributeFuriganaInflected(c[0], c[1], c[2]);
        std::string rebuilt;
        for (const auto &s : segments)
        {
            rebuilt += s.text;
        }
        EXPECT_EQ(rebuilt, c[0]) << "segments did not reconstruct " << c[0];
    }
}

TEST(FuriganaInflected, EmptyInputs)
{
    EXPECT_TRUE(distributeFuriganaInflected("", "食べる", "たべる").empty());
    expectSegments(distributeFuriganaInflected("食べる", "", ""), {{"食べる", ""}});
}

// ── Display rule ─────────────────────────────────────────────────────────
//
// What the word card asks for. The card is opened by hovering scanned text, so
// the surface on screen is usually conjugated while the entry behind it is not.
// These pin which alignment wins, because getting it wrong is invisible: both
// branches return renderable segments, so a card wired to the wrong one looks
// fine and simply annotates a word the reader cannot see.

TEST(FuriganaDisplay, AnnotatesTheFormOnScreenRatherThanTheDictionaryForm)
{
    // The regression this rule exists to prevent: hovering 認めました must not
    // answer with ruby over 認める. The reader can only see the former.
    const auto shown = distributeFuriganaForDisplay("認めました", "認める", "みとめる");

    std::string rebuilt;
    for (const auto &s : shown)
    {
        rebuilt += s.text;
    }
    EXPECT_EQ(rebuilt, "認めました") << "the card must render exactly the scanned word";
    ASSERT_FALSE(shown.empty());
    EXPECT_EQ(shown.front().text, "認");
    EXPECT_EQ(shown.front().furigana, "みと");
}

TEST(FuriganaDisplay, AnnotatesTheShortUnitsTheAnalyserProduces)
{
    // The shapes that reach the card in practice: UniDic's short units, as
    // the analyser cuts them (kaiwa_cli analyze; MeCab cut them the same
    // way until spec 034 retired it): 高くて is 高く|て and 食べさせられた is
    // 食べ|させ|られ|た, so
    // the surface handed to the card is a bare stem, not the full
    // conjugation. Those stems are exactly
    // the tokens the stemmer fallback resolves to a dictionary entry, which is
    // where scanned and dictionary forms diverge — and therefore the only
    // place this feature can fire at all.
    expectSegments(distributeFuriganaForDisplay("高く", "高い", "たかい"), {{"高", "たか"}, {"く", ""}});
    expectSegments(distributeFuriganaForDisplay("読ま", "読む", "よむ"), {{"読", "よ"}, {"ま", ""}});
    expectSegments(distributeFuriganaForDisplay("食べ", "食べる", "たべる"), {{"食", "た"}, {"べ", ""}});
}

TEST(FuriganaDisplay, NoScannedSurfaceFallsBackToTheDictionaryForm)
{
    // Entries reached by dictionary search carry no scanned surface; the card
    // must still show ruby rather than nothing.
    expectSegments(distributeFuriganaForDisplay("", "食べる", "たべる"), {{"食", "た"}, {"べる", ""}});
}

TEST(FuriganaDisplay, UninflectedHoverIsTheDictionaryForm)
{
    expectSegments(distributeFuriganaForDisplay("食べる", "食べる", "たべる"), {{"食", "た"}, {"べる", ""}});
}

TEST(FuriganaDisplay, KeepsTheDisplayedSpellingOfAMultiSpellingEntry)
{
    // The JMdict entry's first spelling may be ついて行く, while the text on
    // screen is 付いて行く. Alignment must use the displayed spelling or it
    // will discard all ruby for the word.
    expectSegments(distributeFuriganaForDisplay("付いて行く", "付いて行く", "ついていく"),
                   {{"付", "つ"}, {"いて", ""}, {"行", "い"}, {"く", ""}});
}

TEST(FuriganaDisplay, AlwaysReconstructsTheScannedSurface)
{
    // The invariant the renderer depends on, across both branches.
    const std::vector<std::array<std::string, 3>> cases = {
        {"認めました", "認める", "みとめる"},   {"食べました", "食べる", "たべる"}, {"書いて", "書く", "かく"},
        {"取り出した", "取り出す", "とりだす"}, {"飲みます", "食べる", "たべる"},   {"高くて", "高い", "たかい"},
    };

    for (const auto &c : cases)
    {
        std::string rebuilt;
        for (const auto &s : distributeFuriganaForDisplay(c[0], c[1], c[2]))
        {
            rebuilt += s.text;
        }
        EXPECT_EQ(rebuilt, c[0]) << "display segments did not reconstruct " << c[0];
    }
}
} // anonymous namespace

TEST(ReadingAnnotations, WatchScriptsPreserveSurfaceAndInflectedTails)
{
    const std::string surface = "食べました";
    const std::string dictionary = "食べる";
    const std::string reading = "たべる";
    const auto kana = Nihongo::readingAnnotations(surface, dictionary, reading, "kana");
    EXPECT_EQ(kana, Nihongo::distributeFuriganaForDisplay(surface, dictionary, reading));
    for (const auto &mode : {"off", "romaji", "kiriji"})
    {
        const auto annotated = Nihongo::readingAnnotations(surface, dictionary, reading, mode);
        std::string joined;
        for (const auto &segment : annotated)
        {
            joined += segment.text;
        }
        EXPECT_EQ(joined, surface);
        ASSERT_EQ(annotated.size(), kana.size());
        if (std::string(mode) == "off")
        {
            for (const auto &segment : annotated)
            {
                EXPECT_TRUE(segment.furigana.empty());
            }
        }
        else
        {
            EXPECT_FALSE(annotated.front().furigana.empty());
            EXPECT_FALSE(annotated.back().furigana.empty());
        }
    }
    EXPECT_EQ(Nihongo::readingAnnotations("ねこ", "", "", "romaji").front().furigana, "neko");
    EXPECT_EQ(Nihongo::readingAnnotations("ねこ", "", "", "kiriji").front().furigana, "нэко");
    EXPECT_TRUE(Nihongo::readingAnnotations("謎", "", "", "romaji").front().furigana.empty());
    EXPECT_EQ(Nihongo::readingAnnotations(surface, dictionary, reading, "unknown"), kana);
}

TEST(ReadingAnnotations, CoverageSeparatesKanjiFromKanaInEveryScript)
{
    const std::string surface = "食べました";
    for (const auto &script : {"kana", "romaji", "kiriji"})
    {
        const auto kanji = Nihongo::readingAnnotations(surface, "食べる", "たべる", script, "kanji");
        const auto all = Nihongo::readingAnnotations(surface, "食べる", "たべる", script, "all");
        ASSERT_EQ(kanji.size(), all.size());
        ASSERT_GT(kanji.size(), 1u);
        EXPECT_FALSE(kanji.front().furigana.empty());
        EXPECT_TRUE(kanji.back().furigana.empty());
        EXPECT_FALSE(all.back().furigana.empty());
        EXPECT_TRUE(Nihongo::readingAnnotations("ネコ", "", "ねこ", script, "kanji").front().furigana.empty());
        EXPECT_EQ(kanji.front().furigana, all.front().furigana);
        EXPECT_TRUE(Nihongo::readingAnnotations("ねこ", "", "", script, "kanji").front().furigana.empty());
        EXPECT_FALSE(Nihongo::readingAnnotations("ねこ", "", "", script, "all").front().furigana.empty());
        EXPECT_TRUE(Nihongo::readingAnnotations(surface, "食べる", "たべる", "off", "all").front().furigana.empty());
    }
}
