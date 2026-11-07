#include <gtest/gtest.h>
#include "ocr/gpu_race_policy.hh"

using Policy = Kaiwa::OCR::GpuRacePolicy;
using Stage = Policy::Stage;

TEST(GpuRacePolicy, LossesOnlyPauseTheStageAndSizeThatWasMeasured)
{
    Policy policy;
    EXPECT_FALSE(policy.observe(Stage::Recognition, 1700, false, 100));
    EXPECT_FALSE(policy.observe(Stage::Recognition, 1700, false, 100));
    EXPECT_TRUE(policy.observe(Stage::Recognition, 1700, false, 100));
    EXPECT_EQ(policy.choice(Stage::Recognition, 1800, 101), Policy::Choice::Cpu);
    EXPECT_EQ(policy.choice(Stage::Recognition, 17000, 101), Policy::Choice::Probe);
    EXPECT_EQ(policy.choice(Stage::Detection, 1700, 101), Policy::Choice::Probe);
    EXPECT_EQ(policy.choice(Stage::Recognition, 1700, 300100), Policy::Choice::Probe);
}

TEST(GpuRacePolicy, CalibrationEndsAfterThreeSamplesEvenWhenTheGpuWins)
{
    Policy policy;
    policy.observe(Stage::Detection, 300000, true, 100);
    policy.observe(Stage::Detection, 300000, false, 100);
    EXPECT_TRUE(policy.observe(Stage::Detection, 300000, true, 100));
    EXPECT_EQ(policy.choice(Stage::Detection, 300000, 101), Policy::Choice::Gpu);
    policy.forget(Stage::Detection, 300000); // a failed cached GPU run retries the CPU
    EXPECT_EQ(policy.choice(Stage::Detection, 300000, 101), Policy::Choice::Probe);
    policy.observe(Stage::Detection, 300000, false, 100);
    policy.observe(Stage::Detection, 300000, false, 100);
    policy.observe(Stage::Detection, 300000, false, 100);
    EXPECT_EQ(policy.choice(Stage::Detection, 300000, 101), Policy::Choice::Cpu);
    policy.reset();
    EXPECT_EQ(policy.choice(Stage::Detection, 300000, 101), Policy::Choice::Probe);
}
