#include <cstdint>
#include <gtest/gtest.h>
#include "kaiwa_runtime.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"

#include "metrics/profiler.hh"

#include <chrono>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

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
    /// Skips grouped by the reason the test gave. A suite that passes by
    /// skipping everything looks exactly like a suite that passes; this is
    /// how the difference gets printed (repo review 2026-09-14, R08).
    std::map<std::string, int32_t> skipReasons;
    int32_t nFailures;
    std::chrono::high_resolution_clock::time_point start_time;

    /// The reason up to its first colon or semicolon, so "Test image not
    /// found: a.png" and "... b.png" count as one capability rather than as
    /// many messages.
    static std::string skipReasonOf(const ::testing::TestResult &result)
    {
        for (int32_t i = 0; i < result.total_part_count(); ++i)
        {
            const auto &part = result.GetTestPartResult(i);
            if (!part.skipped())
            {
                continue;
            }
            std::string why = part.message() != nullptr ? part.message() : "";
            // "Skipped: this test rebuilds the real corpus..." - the word
            // before the colon is not the reason, the clause after it is.
            if (why.rfind("Skipped:", 0) == 0)
            {
                why.erase(0, 8);
                why.erase(0, why.find_first_not_of(' '));
            }
            const auto cut = why.find_first_of(":;\n");
            if (cut != std::string::npos)
            {
                why.erase(cut);
            }
            while (!why.empty() && (why.back() == ' ' || why.back() == '.'))
            {
                why.pop_back();
            }
            return why.empty() ? "(no reason given)" : why;
        }
        return "(no reason given)";
    }

    // Called before a test starts.
    virtual void OnTestStart(const ::testing::TestInfo &test_info) override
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
        if (test_info.result()->Skipped())
        {
            ++skipReasons[skipReasonOf(*test_info.result())];
        }
        printf("*** Test %s.%s ending with %d failures.\n", test_info.test_case_name(), test_info.name(), nFailures);
    }

    virtual void OnTestProgramStart(const ::testing::UnitTest & /*unit_test*/) override
    {
        start_time = std::chrono::high_resolution_clock::now();
    }

    /// Write the profiler report, when one was asked for and the build
    /// records anything. KAIWA_PROFILE_OUT names the base path; the
    /// profiler appends .txt and .csv.
    static void dumpProfile()
    {
        // NOLINTNEXTLINE(concurrency-mt-unsafe) read once, after the tests have run
        const char *base = std::getenv("KAIWA_PROFILE_OUT");
        if (base == nullptr || base[0] == 0)
        {
            return;
        }
        if (!Kaiwa::Metrics::enabled())
        {
            printf("\nKAIWA_PROFILE_OUT is set but this build records nothing.\n"
                   "Configure with -DKAIWA_PROFILING=ON.\n");
            return;
        }
        const std::size_t sites = Kaiwa::Metrics::siteCount();
        if (Kaiwa::Metrics::dump(base))
        {
            printf("\nProfiler: %zu call sites -> %s.txt / %s.csv\n", sites, base, base);
        }
        else
        {
            printf("\nProfiler: nothing written to %s (no samples, or path not writable)\n", base);
        }
    }

    virtual void OnTestProgramEnd(const ::testing::UnitTest &unit_test) override
    {
        dumpProfile();
        auto end_time = std::chrono::high_resolution_clock::now();
        auto duration = std::chrono::duration_cast<std::chrono::seconds>(end_time - start_time);
        const auto minutes = static_cast<int32_t>(duration.count() / 60);
        const auto seconds = static_cast<int32_t>(duration.count() % 60);

        if (!failed_tests.empty())
        {
            printf("\n=== Failed Tests ===\n");
            for (const auto &test : failed_tests)
            {
                printf("%s\n", test.c_str());
            }
        }

        if (!skipReasons.empty())
        {
            printf("\n=== Skipped, by reason ===\n");
            for (const auto &[why, count] : skipReasons)
            {
                printf("%5d  %s\n", count, why.c_str());
            }
        }

        // "Passed tests:" and "Total tests:" are read by the CI workflow
        // (tests.yml); their wording is part of the interface.
        printf("\n=== Test Summary ===\n");
        printf("Total tests: %d\n", unit_test.total_test_count());
        printf("Passed tests: %d\n", unit_test.successful_test_count());
        printf("Skipped tests: %d\n", unit_test.skipped_test_count());
        printf("Failed tests: %d\n", unit_test.failed_test_count());
        printf("Total time: %d minutes %d seconds\n", minutes, seconds);
    }

    // Called after a failed assertion or a SUCCEED() invocation.
    virtual void OnTestPartResult(const ::testing::TestPartResult &test_part_result) override
    {
        if (test_part_result.nonfatally_failed())
        {
            nFailures++;
        }

        printf("%s in %s:%d\n%s\n", test_part_result.failed() ? "*** Failure" : "Success", test_part_result.file_name(),
               test_part_result.line_number(), test_part_result.summary());
    }
};

int main(int32_t argc, char *argv[])
{
    kaiwaCoreInit(); // the file-logging DllMain used to set up on load (#366)
    ::testing::InitGoogleTest(&argc, argv);
    // --corpus <file>: the dictionary database to test against, instead of
    // the one beside the binary - how CI hands over the published corpus
    // (spec 026 T048, research R19), and the UI host's option of the same name.
    for (int32_t i = 1; i + 1 < argc; ++i)
    {
        if (std::string(argv[i]) == "--corpus")
        {
            Settings::setDatabasePathOverrides(argv[i + 1], "");
            printf("Corpus: %s\n", argv[i + 1]);
        }
    }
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
    // Before returning, while logging still works (kaiwa_runtime.cc,
    // afterMain): the metrics report and the scratch cleanup log.
    kaiwaCoreShutdown();
    return result;
}
