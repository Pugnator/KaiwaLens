/// @file fatal.cc
/// @brief The last resort for an error nothing else handled (see
/// fatal.hh).

#include "kaiwa/platform/fatal.hh"

#include "logger/log.hpp"
#include <cstdint>
#include <tinylog/tinylog.hpp>

#include <atomic>
#include <cstdlib>

namespace Kaiwa::Platform::Fatal
{

namespace
{
Tell g_tell;
std::function<void()> g_dump;
/// Once: a second fatal error while the first is told (the message box
/// runs its own loop) must not start a second message.
std::atomic<bool> g_ending{false};

void finish(const std::string &detail) noexcept
{
    try
    {
        LOG_ERROR("Fatal: an error nothing handled ends the program: {}\n", detail);
    }
    catch (...) // NOLINT(bugprone-empty-catch): the log itself failed; the rest still runs
    {
    }
    tinylog::wait_idle(); // the line is on disk before anything else can fail
    tinylog::flush();
    try
    {
        if (g_dump)
        {
            g_dump();
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch): no dump; the learner is still told
    {
    }
    try
    {
        if (g_tell)
        {
            g_tell(detail);
        }
    }
    catch (...) // NOLINT(bugprone-empty-catch): nothing is left to tell it with
    {
    }
}

[[noreturn]] void onTerminate() noexcept
{
    if (!g_ending.exchange(true))
    {
        std::string detail;
        try
        {
            detail = describe(std::current_exception());
        }
        catch (...) // NOLINT(bugprone-empty-catch): out of memory: say nothing specific
        {
        }
        finish(detail);
    }
    std::_Exit(EXIT_FAILURE);
}
} // namespace

std::string describe(const std::exception_ptr &error)
{
    if (!error)
    {
        return "the program was ended without an error to name (std::terminate)";
    }
    try
    {
        std::rethrow_exception(error);
    }
    catch (const std::exception &e)
    {
        return e.what();
    }
    catch (...)
    {
        return "an error of an unknown kind";
    }
}

void install(Tell tell, std::function<void()> dump)
{
    g_tell = std::move(tell);
    g_dump = std::move(dump);
    g_ending = false;
    std::set_terminate(onTerminate);
}

int32_t guard(const std::function<int32_t()> &body) noexcept
{
    try
    {
        return body();
    }
    catch (...)
    {
        if (!g_ending.exchange(true))
        {
            std::string detail;
            try
            {
                detail = describe(std::current_exception());
            }
            catch (...) // NOLINT(bugprone-empty-catch): out of memory: say nothing specific
            {
            }
            finish(detail);
        }
        return EXIT_FAILURE;
    }
}

} // namespace Kaiwa::Platform::Fatal
