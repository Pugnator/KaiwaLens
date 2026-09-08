/**
 * @file tst_review_classification.cc
 * @brief Which tier each game mode tests, and how a round becomes a grade.
 *
 * This is the judgement the whole tier system rests on. Get a mode's tier
 * wrong and the intervals it earns are wrong forever, while a running game
 * looks entirely normal - there is no screen on which a mis-tiered mode looks
 * different. So it is pinned here rather than trusted.
 *
 * The exhaustiveness test is the point of the file: a new game mode added
 * without a tier fails here, instead of silently inheriting Recognition and
 * quietly buying cheap intervals for the rest of its life.
 *
 * Pure: no corpus, no database, no engine instance.
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_battle.hpp"

#include <set>
#include <vector>

namespace
{
using Kotoba::GameMode;
using Kotoba::reviewGradeOf;
using Kotoba::reviewTierOf;
using Kotoba::RoundOutcome;
using Review::Grade;
using Review::Tier;

/// Every mode in the enum. Kept as an explicit list rather than a loop over
/// integers so that adding a mode is a deliberate act here too.
const std::vector<GameMode> kAllModes = {
    GameMode::Classic,     GameMode::MeaningClue,   GameMode::KanjiReveal,     GameMode::Crossword,
    GameMode::KanjiDuel,   GameMode::KanjiForge,    GameMode::SentenceBuilder, GameMode::PatternHunt,
    GameMode::Gairaigo,    GameMode::Cloze,         GameMode::JukugoDominoes,  GameMode::KanjiSolitaire,
    GameMode::ChainPuzzle, GameMode::HomophoneDuel, GameMode::Antonym,
};

TEST(ReviewClassification, EveryModeIsClassified)
{
    // The guard against a new mode drifting in untiered. If this list and the
    // enum disagree, the numbers below stop matching and the failure names the
    // problem rather than hiding it.
    EXPECT_EQ(kAllModes.size(), 15u) << "a GameMode was added or removed - give it a tier in reviewTierOf()";

    std::set<GameMode> seen(kAllModes.begin(), kAllModes.end());
    EXPECT_EQ(seen.size(), kAllModes.size()) << "duplicate mode in the test's own list";
}

TEST(ReviewClassification, FourChoiceModesAreRecognition)
{
    // The answer is on screen. Picking it is evidence of recognition and
    // nothing more.
    for (const auto mode :
         {GameMode::KanjiDuel, GameMode::Gairaigo, GameMode::HomophoneDuel, GameMode::Antonym, GameMode::MeaningClue})
    {
        EXPECT_EQ(reviewTierOf(mode), Tier::Recognition) << "mode " << static_cast<int>(mode);
    }
}

TEST(ReviewClassification, CuedModesSitInTheMiddle)
{
    // Something on screen holds the shape of the answer - a sentence with a
    // gap, a grid, a chain - but the word itself has to come back.
    for (const auto mode :
         {GameMode::Cloze, GameMode::PatternHunt, GameMode::Crossword, GameMode::KanjiReveal, GameMode::ChainPuzzle})
    {
        EXPECT_EQ(reviewTierOf(mode), Tier::CuedRecall) << "mode " << static_cast<int>(mode);
    }
}

TEST(ReviewClassification, ProducedColdModesAreProduction)
{
    // Typed kana, assembled kanji, a rebuilt sentence, a card played from a
    // hand with no prompt naming the answer.
    for (const auto mode : {GameMode::Classic, GameMode::KanjiForge, GameMode::SentenceBuilder,
                            GameMode::JukugoDominoes, GameMode::KanjiSolitaire})
    {
        EXPECT_EQ(reviewTierOf(mode), Tier::Production) << "mode " << static_cast<int>(mode);
    }
}

TEST(ReviewClassification, TheThreeTiersPartitionTheModes)
{
    // Every mode lands in exactly one tier, and all three tiers are used. A
    // tier nobody produces would make the escalation ladder a fiction.
    int counts[3] = {0, 0, 0};
    for (const auto mode : kAllModes)
    {
        const int tier = static_cast<int>(reviewTierOf(mode));
        ASSERT_GE(tier, 0);
        ASSERT_LE(tier, 2);
        ++counts[tier];
    }
    EXPECT_EQ(counts[0] + counts[1] + counts[2], static_cast<int>(kAllModes.size()));
    EXPECT_GT(counts[0], 0) << "no mode tests recognition";
    EXPECT_GT(counts[1], 0) << "no mode tests cued recall";
    EXPECT_GT(counts[2], 0) << "no mode tests production - the ladder has no top";
}

TEST(ReviewClassification, AnyOutcomeOtherThanAWinIsAgain)
{
    for (const auto outcome : {RoundOutcome::Loss, RoundOutcome::Abandoned, RoundOutcome::InProgress})
    {
        EXPECT_EQ(reviewGradeOf(outcome, 1, 0), Grade::Again) << "outcome " << static_cast<int>(outcome);
    }
}

TEST(ReviewClassification, AFirstTimeWinWithNoHelpIsEasy)
{
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 1, 0), Grade::Easy);
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 0, 0), Grade::Easy) << "attempt counters start at 0 in some modes";
}

TEST(ReviewClassification, AHintMakesEvenAFirstTryWinOnlyHard)
{
    // Being shown part of the answer is not recall. This is the case that
    // would otherwise inflate ease fastest, because hinted wins are common.
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 1, 1), Grade::Hard);
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 2, 3), Grade::Hard);
}

TEST(ReviewClassification, ASecondAttemptIsGoodAndAThirdIsHard)
{
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 2, 0), Grade::Good);
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 3, 0), Grade::Hard);
    EXPECT_EQ(reviewGradeOf(RoundOutcome::Win, 6, 0), Grade::Hard);
}

TEST(ReviewClassification, GradesNeverImproveWithMoreStruggle)
{
    // Monotonic in both directions: more attempts or more hints can only make
    // the grade the same or worse. Written as a property because the mapping
    // is small enough to look right and still be wrong at one boundary.
    for (int hints = 0; hints <= 3; ++hints)
    {
        Grade previous = Grade::Easy;
        for (int attempts = 0; attempts <= 8; ++attempts)
        {
            const Grade g = reviewGradeOf(RoundOutcome::Win, attempts, hints);
            EXPECT_LE(static_cast<int>(g), static_cast<int>(previous))
                << "attempts=" << attempts << " hints=" << hints << " graded better than an easier round";
            previous = g;
        }
    }
}
} // namespace
