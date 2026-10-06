/**
 * @file main.cc
 * @brief analyser_tests: the analyser's own tests (spec 034 US4), on mocks,
 *        linking kaiwa_analyser alone - no corpus, no Lua, no application.
 */
#include <cstdint>
#include <gtest/gtest.h>

#include <cstdio>

int main(int32_t argc, char *argv[])
{
    ::testing::InitGoogleTest(&argc, argv);
    const int32_t result = RUN_ALL_TESTS();
    const ::testing::UnitTest &unit = *::testing::UnitTest::GetInstance();
    // The summary lines cpp_tests prints, which CI reads.
    std::printf("\n=== Test Summary ===\nTotal tests: %d\nPassed tests: %d\nSkipped tests: %d\nFailed tests: %d\n",
                unit.total_test_count(), unit.successful_test_count(), unit.skipped_test_count(),
                unit.failed_test_count());
    return result;
}
