/**
 * @file tst_familiarity.cc
 * @brief The familiarity rule (spec 022, US2), without a window.
 *
 * The rule decides what colour every word on the strip is, so it is the one
 * piece a learner will notice being wrong. It queries nothing, which is what
 * makes these assertions possible at all.
 */
#include "familiarity.hpp"

#include <gtest/gtest.h>

using KaiwaUI::Familiarity;
using KaiwaUI::familiarityLegend;
using KaiwaUI::familiarityOf;
using KaiwaUI::FamiliarityRule;

namespace
{
bool mentions(const std::string &haystack, const std::string &needle)
{
    return haystack.find(needle) != std::string::npos;
}
} // namespace

TEST(Familiarity, AWordNeverLookedUpIsNew)
{
    EXPECT_EQ(familiarityOf(0, false, FamiliarityRule{}), Familiarity::New);
    EXPECT_EQ(familiarityOf(1, false, FamiliarityRule{}), Familiarity::New);
}

TEST(Familiarity, ThresholdsAreInclusive)
{
    const FamiliarityRule rule{2, 5};
    EXPECT_EQ(familiarityOf(1, false, rule), Familiarity::New);
    EXPECT_EQ(familiarityOf(2, false, rule), Familiarity::Learning) << "exactly learningDays must be Learning";
    EXPECT_EQ(familiarityOf(4, false, rule), Familiarity::Learning);
    EXPECT_EQ(familiarityOf(5, false, rule), Familiarity::Known) << "exactly knownDays must be Known";
    EXPECT_EQ(familiarityOf(50, false, rule), Familiarity::Known);
}

TEST(Familiarity, SavingAWordMakesItAtLeastLearning)
{
    // Saving is a deliberate act of study; it must not leave the word looking
    // untouched on the strip (US3 scenario 2). It cannot make it Known - the
    // learner has not met it again yet.
    EXPECT_EQ(familiarityOf(0, true, FamiliarityRule{2, 5}), Familiarity::Learning);
    EXPECT_EQ(familiarityOf(5, true, FamiliarityRule{2, 5}), Familiarity::Known);
}

TEST(Familiarity, ContradictoryThresholdsResolveToTheStricterRule)
{
    // A learner can type known=1, learning=4. Rather than crash or make Known
    // easier to reach than Learning, the stricter reading wins - and the
    // legend reports the repaired numbers, so the screen and the code agree.
    const FamiliarityRule upsideDown{4, 1};
    EXPECT_EQ(familiarityOf(2, false, upsideDown), Familiarity::New);
    EXPECT_EQ(familiarityOf(4, false, upsideDown), Familiarity::Known);
    EXPECT_TRUE(mentions(familiarityLegend(upsideDown), "4"));
}

TEST(Familiarity, TheLegendNamesTheStatesAndTheThresholdsInForce)
{
    const std::string legend = familiarityLegend(FamiliarityRule{3, 7});
    EXPECT_TRUE(mentions(legend, "new"));
    EXPECT_TRUE(mentions(legend, "learning"));
    EXPECT_TRUE(mentions(legend, "known"));
    EXPECT_TRUE(mentions(legend, "3")) << "the legend must state the rule ACTUALLY in force: " << legend;
    EXPECT_TRUE(mentions(legend, "7")) << legend;
    // The screen speaks the user's language (constitution IV): no internal
    // vocabulary in a string the learner reads.
    EXPECT_FALSE(mentions(legend, "distinctDays"));
    EXPECT_FALSE(mentions(legend, "LookupLog"));
}

TEST(Familiarity, ZeroThresholdsDoNotMakeEveryWordKnown)
{
    // A rule of all zeroes is a configuration accident, not an instruction to
    // paint an untouched screen as mastered.
    EXPECT_EQ(familiarityOf(0, false, FamiliarityRule{0, 0}), Familiarity::Learning);
}
