/**
 * @file ac_worker.hpp
 * @brief Worker thread with command queue for async AnkiConnect operations.
 */

#ifndef AC_WORKER_HPP
#define AC_WORKER_HPP

#include <nihongo/anki/ac_types.h>
#include <atomic>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>

namespace Anki
{

    /**
     * Command types for the worker thread.
     */
    enum class CommandType
    {
        ImportDue,
        AddNote,
        AddBatch,
        CheckConnection
    };

    /**
     * Base command submitted to the worker thread.
     */
    struct AcCommand
    {
        CommandType type;
        virtual ~AcCommand() = default;
    };

    /**
     * Worker thread that processes AnkiConnect commands sequentially.
     *
     * Only one command runs at a time. The caller enqueues commands and
     * polls for results. Progress and log callbacks are invoked on the
     * worker thread.
     */
    class AcWorker
    {
    public:
        using CommandHandler = std::function<AcResult(AcCommand &, std::atomic<bool> &)>;

        AcWorker();
        ~AcWorker();

        /**
         * Enqueue a command for processing.
         * @return false if the worker is already busy.
         */
        bool enqueue(std::unique_ptr<AcCommand> cmd);

        /** Check if a command is currently executing. */
        bool isBusy() const { return busy_.load(); }

        /** Request cancellation of the current command. */
        void requestCancel() { cancelRequested_.store(true); }

        /** Check if cancellation has been requested. */
        bool isCancelRequested() const { return cancelRequested_.load(); }

        /** Get the result of the last completed operation. */
        AcResult getLastResult() const;

        /** Get the last error string. */
        std::string getLastError() const;

        /** Set the command handler (called by AcContext). */
        void setCommandHandler(CommandHandler handler) { handler_ = std::move(handler); }

        // Callbacks
        void setProgressCallback(AcProgressCallback cb, void *userData);
        void setLogCallback(AcLogCallback cb, void *userData);

        /** Report progress (called from command handlers). */
        void reportProgress(int percent, const char *stage, const std::string &message);

        /** Log a message (called from command handlers). */
        void log(AcLogLevel level, const std::string &message);

    private:
        void run();

        std::jthread thread_;
        std::atomic<bool> stop_{false};
        std::atomic<bool> busy_{false};
        std::atomic<bool> cancelRequested_{false};

        std::mutex queueMutex_;
        std::condition_variable queueCv_;
        std::unique_ptr<AcCommand> pendingCmd_;

        mutable std::mutex resultMutex_;
        AcResult lastResult_{};
        std::string lastErrorStr_;

        std::mutex callbackMutex_;
        AcProgressCallback progressCb_{nullptr};
        void *progressUserData_{nullptr};
        AcLogCallback logCb_{nullptr};
        void *logUserData_{nullptr};

        CommandHandler handler_;
    };

} // namespace Anki

#endif // AC_WORKER_HPP
