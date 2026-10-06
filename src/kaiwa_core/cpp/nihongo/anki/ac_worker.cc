/**
 * @file ac_worker.cc
 * @brief Worker thread implementation.
 */

#include "ac_worker.hh"
#include <cstdint>

namespace Anki
{
using enum AcErrorCode;

AcWorker::AcWorker()
{
    thread_ = std::jthread(&AcWorker::run, this);
}

AcWorker::~AcWorker()
{
    {
        std::scoped_lock lock(queueMutex_);
        stop_.store(true);
    }
    queueCv_.notify_one();
    if (thread_.joinable())
    {
        thread_.join();
    }
}

bool AcWorker::enqueue(std::unique_ptr<AcCommand> cmd)
{
    if (busy_.load())
    {
        return false;
    }

    {
        std::scoped_lock lock(queueMutex_);
        if (pendingCmd_)
        {
            return false; // Already have a pending command
        }
        pendingCmd_ = std::move(cmd);
        cancelRequested_.store(false);
    }
    queueCv_.notify_one();
    return true;
}

AcResult AcWorker::getLastResult() const
{
    std::scoped_lock lock(resultMutex_);
    return lastResult_;
}

std::string AcWorker::getLastError() const
{
    std::scoped_lock lock(resultMutex_);
    return lastErrorStr_;
}

void AcWorker::setProgressCallback(AcProgressCallback cb, void *userData)
{
    std::scoped_lock lock(callbackMutex_);
    progressCb_ = cb;
    progressUserData_ = userData;
}

void AcWorker::setLogCallback(AcLogCallback cb, void *userData)
{
    std::scoped_lock lock(callbackMutex_);
    logCb_ = cb;
    logUserData_ = userData;
}

void AcWorker::reportProgress(int32_t percent, const char *stage, const std::string &message)
{
    std::scoped_lock lock(callbackMutex_);
    if (progressCb_)
    {
        progressCb_(percent, stage, message.c_str(), progressUserData_);
    }
}

void AcWorker::log(AcLogLevel level, const std::string &message)
{
    std::scoped_lock lock(callbackMutex_);
    if (logCb_)
    {
        logCb_(static_cast<int32_t>(level), message.c_str(), logUserData_);
    }
}

void AcWorker::run()
{
    while (true)
    {
        std::unique_ptr<AcCommand> cmd;
        {
            std::unique_lock lock(queueMutex_);
            queueCv_.wait(lock, [this] { return stop_.load() || pendingCmd_ != nullptr; });

            if (stop_.load() && !pendingCmd_)
            {
                break;
            }

            cmd = std::move(pendingCmd_);
        }

        if (!cmd)
        {
            continue;
        }

        busy_.store(true);

        AcResult result{};
        result.error_code = AC_ERR_UNKNOWN;
        result.count = 0;
        result.note_id = 0;
        result.error_message = nullptr;

        try
        {
            if (handler_)
            {
                result = handler_(*cmd, cancelRequested_);
            }
        }
        catch (const std::exception &e) // NOSONAR — worker thread boundary
        {
            std::scoped_lock lock(resultMutex_);
            lastErrorStr_ = e.what();
            result.error_code = AC_ERR_UNKNOWN;
            result.error_message = lastErrorStr_.c_str();
        }

        {
            std::scoped_lock lock(resultMutex_);
            lastResult_ = result;
            if (result.error_message && result.error_code != AC_OK)
            {
                lastErrorStr_ = result.error_message;
            }
            lastResult_.error_message = lastErrorStr_.c_str();
        }

        busy_.store(false);
        cancelRequested_.store(false);

        // The caller's callback, outside the handler's catch: whatever it
        // throws stays here, and the worker takes the next command.
        try
        {
            reportProgress(100, "done", "Operation complete");
        }
        catch (const std::exception &e) // NOSONAR — worker thread boundary
        {
            std::scoped_lock lock(resultMutex_);
            lastErrorStr_ = std::string("the progress callback failed: ") + e.what();
        }
    }
}

} // namespace Anki
