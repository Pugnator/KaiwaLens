/**
 * @file tst_pitch_accent.cc
 * @brief Pitch accent from UniDic's accent type (issue #289 §4).
 *
 * No dictionary required — these are the pure algorithms. The accent values
 * used here are the real ones from unidic-cwj-3.1.0, so the tests double as a
 * record of what the data actually says.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "nihongo/pitch_accent.hh"

#include <string>
#include <vector>

namespace
{
using Nihongo::getKanaMorae;
using Nihongo::getMoraPitches;
using Nihongo::getPitchCategory;
using Nihongo::isFollowingParticleHigh;
using Nihongo::MoraPitch;
using Nihongo::parseAccentTypes;
using Nihongo::PitchCategory;

/// "LHH" spelling of a contour, so expectations read like the notation.
std::string contour(int32_t accentType, std::size_t moraCount)
{
    std::string out;
    for (auto p : getMoraPitches(accentType, moraCount))
    {
        out += (p == MoraPitch::High) ? 'H' : 'L';
    }
    return out;
}

// ── Morae ────────────────────────────────────────────────────────────────

TEST(KanaMorae, SmallKanaJoinsThePrecedingMora)
{
    // The case the whole notion of a mora exists for: きょ is one beat.
    EXPECT_EQ(getKanaMorae("きょう"), (std::vector<std::string>{"きょ", "う"}));
    EXPECT_EQ(getKanaMorae("きよう"), (std::vector<std::string>{"き", "よ", "う"}));
}

TEST(KanaMorae, LongVowelSokuonAndNAreTheirOwnMorae)
{
    EXPECT_EQ(getKanaMorae("コーヒー"), (std::vector<std::string>{"コ", "ー", "ヒ", "ー"}));
    EXPECT_EQ(getKanaMorae("がっこう"), (std::vector<std::string>{"が", "っ", "こ", "う"}));
    EXPECT_EQ(getKanaMorae("にほん"), (std::vector<std::string>{"に", "ほ", "ん"}));
}

TEST(KanaMorae, KatakanaSmallFormsBindToo)
{
    // UniDic's kana field is katakana, so this is the script that matters.
    EXPECT_EQ(getKanaMorae("シェンシェイ"), (std::vector<std::string>{"シェ", "ン", "シェ", "イ"}));
}

TEST(KanaMorae, MoraeAlwaysRebuildTheInput)
{
    for (const char *word : {"きょう", "コーヒー", "がっこう", "ハシ", "シェンシェイ", "", "ー"})
    {
        std::string rebuilt;
        for (const auto &m : getKanaMorae(word))
        {
            rebuilt += m;
        }
        EXPECT_EQ(rebuilt, word) << "morae did not rebuild " << word;
    }
}

TEST(KanaMorae, LeadingSmallKanaStandsAloneRatherThanVanishing)
{
    // Not a real word, but dropping input silently is worse than an odd split.
    EXPECT_EQ(getKanaMorae("ゃあ"), (std::vector<std::string>{"ゃ", "あ"}));
}

// ── aType parsing ────────────────────────────────────────────────────────

TEST(AccentType, ReadsASingleValue)
{
    EXPECT_EQ(parseAccentTypes("0"), std::vector<int32_t>{0});
    EXPECT_EQ(parseAccentTypes("3"), std::vector<int32_t>{3});
}

TEST(AccentType, ReadsTheMultiValuedForm)
{
    // ~18% of unidic-cwj-3.1.0 entries look like this (心/ココロ is "2,3").
    // Reading the field as an integer corrupts one entry in six.
    EXPECT_EQ(parseAccentTypes("2,3"), (std::vector<int32_t>{2, 3}));
}

TEST(AccentType, AbsentDataIsEmptyNotZero)
{
    // "*" must not become 0 — 0 is heiban, a real and common answer.
    EXPECT_TRUE(parseAccentTypes("*").empty());
    EXPECT_TRUE(parseAccentTypes("").empty());
}

TEST(AccentType, NonNumericFieldsAreIgnored)
{
    // aConType values like C1 live in the next column; one arriving here
    // must not be read as heiban.
    EXPECT_TRUE(parseAccentTypes("C1").empty());
    EXPECT_EQ(parseAccentTypes("2,C3"), std::vector<int32_t>{2});
}

// ── Contours ─────────────────────────────────────────────────────────────

TEST(MoraPitches, TheFourShapes)
{
    EXPECT_EQ(contour(0, 3), "LHH"); // 平板
    EXPECT_EQ(contour(1, 3), "HLL"); // 頭高
    EXPECT_EQ(contour(2, 3), "LHL"); // 中高
    EXPECT_EQ(contour(3, 3), "LHH"); // 尾高 — same as heiban on the word alone
}

TEST(MoraPitches, HeibanAndOdakaDifferOnlyOnWhatFollows)
{
    // The reason isFollowingParticleHigh exists: 花が is high on the particle,
    // 端が drops. Identical across the word itself.
    EXPECT_EQ(contour(0, 2), contour(2, 2));
    EXPECT_TRUE(isFollowingParticleHigh(0, 2));
    EXPECT_FALSE(isFollowingParticleHigh(2, 2));
}

TEST(MoraPitches, RealMinimalPairs)
{
    // Values taken from unidic-cwj-3.1.0.
    EXPECT_EQ(contour(1, 2), "HL"); // 箸 ハシ = 1
    EXPECT_EQ(contour(2, 2), "LH"); // 橋 ハシ = 2
    EXPECT_EQ(contour(0, 2), "LH"); // 端 ハシ = 0
    EXPECT_EQ(contour(1, 2), "HL"); // 雨 アメ = 1
    EXPECT_EQ(contour(0, 2), "LH"); // 飴 アメ = 0
}

TEST(MoraPitches, DeclinesRatherThanGuessing)
{
    // A downstep past the end of the word describes some other word.
    EXPECT_TRUE(getMoraPitches(5, 2).empty());
    EXPECT_TRUE(getMoraPitches(1, 0).empty());
    EXPECT_TRUE(getMoraPitches(-1, 3).empty());
}

TEST(MoraPitches, SingleMoraWords)
{
    EXPECT_EQ(contour(0, 1), "L");
    EXPECT_EQ(contour(1, 1), "H");
}

// ── Categories ───────────────────────────────────────────────────────────

TEST(PitchCategoryTest, NamesTheShapes)
{
    EXPECT_EQ(getPitchCategory(0, 3), PitchCategory::Heiban);
    EXPECT_EQ(getPitchCategory(1, 3), PitchCategory::Atamadaka);
    EXPECT_EQ(getPitchCategory(2, 3), PitchCategory::Nakadaka);
    EXPECT_EQ(getPitchCategory(3, 3), PitchCategory::Odaka);
}

TEST(PitchCategoryTest, OneMoraAccentedIsAtamadakaByConvention)
{
    // The downstep is also at the end here, but dictionaries call it 頭高.
    EXPECT_EQ(getPitchCategory(1, 1), PitchCategory::Atamadaka);
}

// The card prints the shape's name and explains it on hover, so a shape that
// has a name but nothing to say about itself would leave the reader exactly
// where the bare "heiban" did.
TEST(PitchCategoryTest, EveryShapeCanExplainItself)
{
    for (const auto category :
         {PitchCategory::Heiban, PitchCategory::Atamadaka, PitchCategory::Nakadaka, PitchCategory::Odaka})
    {
        EXPECT_STRNE(Nihongo::pitchCategoryName(category), "unknown");
        EXPECT_STRNE(Nihongo::pitchCategoryJapanese(category), "");
        EXPECT_STRNE(Nihongo::pitchCategoryDescription(category), "");
    }
}

// The one distinction a learner cannot hear inside the word: 平板 and 尾高
// are both high to the end and differ only on the particle after it, so both
// descriptions have to mention the particle or they describe the same thing.
TEST(PitchCategoryTest, HeibanAndOdakaAreToldApartByTheParticle)
{
    EXPECT_NE(std::string(Nihongo::pitchCategoryDescription(PitchCategory::Heiban)).find("particle"),
              std::string::npos);
    EXPECT_NE(std::string(Nihongo::pitchCategoryDescription(PitchCategory::Odaka)).find("particle"), std::string::npos);
}

TEST(PitchCategoryTest, OutOfRangeHasNoCategory)
{
    EXPECT_FALSE(getPitchCategory(4, 2).has_value());
    EXPECT_FALSE(getPitchCategory(0, 0).has_value());
}
} // anonymous namespace
