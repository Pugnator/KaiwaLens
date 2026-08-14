#include <gtest/gtest.h>
#include "kaiwa_runtime.hpp"
#include "logger/log.hpp"

#include <chrono>

class LoggingEnvironment : public ::testing::Environment
{
  public:
    void SetUp() override
    {
        Log::get().set_level(TraceSeverity::info);
    }

    void TearDown() override
    {
    }
};

class ExpectListener : public ::testing::EmptyTestEventListener
{
    std::vector<std::string> failed_tests;
    int nFailures;
    std::chrono::high_resolution_clock::time_point start_time;

    // Called before a test starts.
    virtual void OnTestStart(const ::testing::TestInfo &test_info)
    {
        nFailures = 0;

        printf("*** Test %s.%s starting.\n", test_info.test_case_name(), test_info.name());
    }

    virtual void OnTestEnd(const ::testing::TestInfo &test_info) override
    {
        if (test_info.result()->Failed()) // Check if the test failed
        {
            failed_tests.emplace_back(std::string(test_info.test_case_name()) + "." + test_info.name());
        }
        printf("*** Test %s.%s ending with %d failures.\n", test_info.test_case_name(), test_info.name(), nFailures);
    }

    virtual void OnTestProgramStart(const ::testing::UnitTest &unit_test) override
    {
        start_time = std::chrono::high_resolution_clock::now();
    }

    virtual void OnTestProgramEnd(const ::testing::UnitTest &unit_test) override
    {
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::seconds>(end_time - start_time);
        int minutes = duration.count() / 60;
        int seconds = duration.count() % 60;

        if (!failed_tests.empty())
        {
            printf("\n=== Failed Tests ===\n");
            for (const auto &test : failed_tests)
            {
                printf("%s\n", test.c_str());
            }
        }

        printf("\n=== Test Summary ===\n");
        printf("Total tests: %d\n", unit_test.total_test_count());
        printf("Passed tests: %d\n", unit_test.successful_test_count());
        printf("Failed tests: %d\n", unit_test.failed_test_count());
        printf("Total time: %d minutes %d seconds\n", minutes, seconds);
    }

    // Called after a failed assertion or a SUCCEED() invocation.
    virtual void OnTestPartResult(const ::testing::TestPartResult &test_part_result)
    {
        if (test_part_result.nonfatally_failed())
        {
            nFailures++;
        }

        printf("%s in %s:%d\n%s\n", test_part_result.failed() ? "*** Failure" : "Success", test_part_result.file_name(),
               test_part_result.line_number(), test_part_result.summary());
    }
};

int main(int argc, char *argv[])
{
    kaiwaCoreInit(); // the file-logging DllMain used to set up on load (#366)
    ::testing::InitGoogleTest(&argc, argv);
    ::testing::TestEventListeners &listeners = ::testing::UnitTest::GetInstance()->listeners();
    ::testing::AddGlobalTestEnvironment(new LoggingEnvironment);
    delete listeners.Release(listeners.default_result_printer());
    listeners.Append(new ExpectListener);
    bool result = RUN_ALL_TESTS();
    if (result == 0)
    {
        printf("All tests passed.\n");
    }
    else
    {
        printf("Some tests failed.\n");
    }
    return result;
}
