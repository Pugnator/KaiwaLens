#pragma once
/// @file ocr_manager.hh
/// @brief Singleton OCR manager — owns the engine instance and a dedicated worker thread.

#include "ocr_engine.hh"
#include <cstdint>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

#ifdef KAIWA_HAS_PADDLEOCR
#include "raster.hh"
#endif

// Forward-declare
namespace Settings
{
class SettingsManager;
}

namespace Kaiwa::OCR
{

/// A shared_ptr read and replaced from several threads: what
/// std::atomic<std::shared_ptr<T>> gives, which libc++ does not have yet
/// (spec 028, the macOS build). A lock held only while the pointer is
/// copied; libstdc++'s specialisation is a lock inside too.
template <typename T> class SharedSlot
{
  public:
    std::shared_ptr<T> load() const
    {
        std::lock_guard lock(mutex_);
        return value_;
    }
    void store(std::shared_ptr<T> value)
    {
        std::lock_guard lock(mutex_);
        value_.swap(value); // the old engine is released after the lock
    }

  private:
    mutable std::mutex mutex_;
    std::shared_ptr<T> value_;
};

/// Thread-safe OCR manager.
///
/// One owned worker thread and a condition-variable queue.
///
/// Usage:
///   OCRManager::get().start(settings);
///   OCRManager::get().submitCapture(mat, x, y, w, h);
///   // … on main thread:
///   if (OCRManager::get().hasResult()) {
///       auto r = OCRManager::get().popResult();
///       // render overlay
///   }
///   OCRManager::get().stop();
class OCRManager
{
  public:
    /// Capture region info (for overlay positioning).
    struct CaptureRegion
    {
        double x = 0, y = 0, w = 0, h = 0;
    };

    enum class Purpose
    {
        Capture,
        Watch,
        WatchPopups
    };
    using Clock = std::chrono::steady_clock;
    /// Text, geometry and timing belong to one capture, consumed under one lock.
    struct CaptureResult
    {
        OCREngineResult result;
        CaptureRegion region;
        uint64_t generation = 0;
        Clock::time_point submittedAt{}, startedAt{}, completedAt{};
        Purpose purpose = Purpose::Capture;
        int32_t maxSide = 0;
    };

    static OCRManager &get();

    /// Start the worker thread and create the engine from settings.
    void start(const Settings::SettingsManager &settings);

    /// Start with a given engine instead of one made from settings. For
    /// tests, which supply an engine that records what it is asked.
    void startWithEngine(std::shared_ptr<IOCREngine> engine, int32_t timeoutMs);

    /// Signal the worker thread to stop and join it.
    void stop();

#ifdef KAIWA_HAS_PADDLEOCR
    /// Submit a captured image for OCR processing.
    void submitCapture(Raster::Image image, double x, double y, double w, double h, Purpose purpose = Purpose::Capture,
                       int32_t maxSide = 0);

    /// The background lane (spec 067 R7): reads for the screen text cache.
    /// A background job runs only when the foreground slot is empty, checked
    /// between runs, so it delays a capture or a Watch frame by at most the
    /// run in progress and never replaces either. Jobs run in the order they
    /// were submitted; @p id comes back with the result.
    void submitBackground(uint64_t id, Raster::Image image, double x, double y, double w, double h);

    /// Withdraws a background job that has not started. False when it already
    /// started or finished.
    bool withdrawBackground(uint64_t id);

    /// Called on the worker thread with each finished background job, already
    /// post-processed. The job's text is never logged here (FR-017).
    using BackgroundCallback = std::function<void(uint64_t id, OCREngineResult &&result, const CaptureRegion &region)>;
    void setBackgroundCallback(BackgroundCallback cb);
#endif

    /// Whether a result is available for the UI to consume.
    bool hasResult() const
    {
        return has_result_.load(std::memory_order_acquire);
    }

    /// Pop the latest result (clears the stored result).
    CaptureResult popResult();

    CaptureRegion lastCaptureRegion() const;

    /// Engine status queries.
    std::string engineName() const;
    std::string executionProvider() const;
    std::string gpuProvider() const;
    bool isReady() const;

    /// Whether the engine is not ready because its model files are missing.
    bool modelsMissing() const;
    bool isProcessing() const
    {
        return processing_.load(std::memory_order_acquire);
    }

    /// Cancel the current OCR operation (if any). Safe to call from any thread.
    void cancel();

    /// Recreate the engine from current settings on the worker thread —
    /// used after a runtime model update (#281) so new models load without
    /// an app restart. Safe to call from any thread.
    void requestEngineReload();

    /// Maximum time to wait for a single OCR inference before giving up.
    void setTimeoutMs(int32_t ms)
    {
        timeout_ms_.store(ms, std::memory_order_relaxed);
    }
    int32_t timeoutMs() const
    {
        return timeout_ms_.load(std::memory_order_relaxed);
    }

    /// Runtime OCR tuning (PaddleOCR only; no-ops for other engines).
    void setDetThreshold(float t);
    void setRecThreshold(float t);
    void setMaxSide(int32_t s);
    float detThreshold() const;
    float recThreshold() const;
    int32_t maxSide() const;

    /// Callback invoked on the worker thread when OCR completes.
    /// The UI can use this to set KaiwaMode::OCR_result (via atomic).
    using CompletionCallback = std::function<void()>;
    void setCompletionCallback(CompletionCallback cb)
    {
        on_complete_ = std::move(cb);
    }

    /// Hook invoked on the worker thread with the fresh result, before it is
    /// published to the UI. Use it for work that would otherwise have to run
    /// on the render thread between frames (e.g. tokenizing the recognised
    /// text for display).
    using ResultPostProcessor = std::function<void(OCREngineResult &)>;
    void setResultPostProcessor(ResultPostProcessor cb)
    {
        post_process_ = std::move(cb);
    }

  private:
    OCRManager() = default;
    ~OCRManager();

    OCRManager(const OCRManager &) = delete;
    OCRManager &operator=(const OCRManager &) = delete;

    void workerLoop();
    void launch(std::shared_ptr<IOCREngine> engine, int32_t timeoutMs);

#ifdef KAIWA_HAS_PADDLEOCR
    /// Cancel the actual run at its deadline. Nullopt means explicit cancellation;
    /// a timeout completes with an empty result, releasing the capture UI.
    /// @p quiet: what is read stays out of the log (OCRRequest::quiet).
    std::optional<OCREngineResult> infer(Raster::Image image, std::stop_source stop, int32_t maxSide = 0,
                                         bool quiet = false);
#endif

    // Engine. shared_ptr so an abandoned (timed-out) inference thread keeps
    // the engine alive until it finishes — stop()/reload must not free it
    // out from under that thread (#279).
    //
    // atomic because the pointer itself is shared across threads, not just
    // the pointee: the UI thread reads it for the status indicator and the
    // tuning setters, start()/stop() write it, and the worker replaces it on
    // a model reload. Concurrent load and store of a plain shared_ptr is a
    // data race — the control-block refcount is atomic, the pointer object
    // is not (#F03). Always load() into a local and use that, so the engine
    // cannot be swapped out between the null check and the call.
    SharedSlot<IOCREngine> engine_;

    // Worker thread
    std::thread worker_;
    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::atomic<bool> running_{false};
    std::atomic<bool> processing_{false};
    std::stop_source active_stop_;
    bool active_foreground_ = false;
    Purpose active_purpose_ = Purpose::Capture;
    uint64_t cancel_epoch_ = 0;
    std::atomic<bool> reload_requested_{false};
    std::atomic<int32_t> timeout_ms_{5000}; // default 5 s

    // Pending capture (single-slot queue: latest capture wins)
#ifdef KAIWA_HAS_PADDLEOCR
    Raster::Image pending_image_;
#endif
    CaptureResult pending_;
    uint64_t generation_ = 0;
    bool has_pending_ = false;

    // Background lane (spec 067 R7): jobs in submission order.
#ifdef KAIWA_HAS_PADDLEOCR
    struct BackgroundJob
    {
        uint64_t id = 0;
        Raster::Image image;
        CaptureRegion region;
    };
    std::deque<BackgroundJob> background_;
    BackgroundCallback on_background_;
    void runBackground(BackgroundJob job, const BackgroundCallback &deliver, std::stop_source stop);
#endif

    // Result
    CaptureResult result_;
    CaptureRegion consumed_region_;
    std::atomic<bool> has_result_{false};

    // Inference threads abandoned after a timeout (#279). The worker stops
    // *waiting* on one, but the process still owns it: it is still running
    // inference against the engine. Previously they were detached, so stop()
    // could return — and the engine and ONNX Runtime could be torn down —
    // while one was mid-Run(), and repeated timeouts could pile up
    // unboundedly with nothing tracking them (#F03).
    //
    // Now each is kept here, finished ones are reaped on the way past, and
    // stop() joins whatever is left.
    //
    // Each carries its own `done` flag, set by the task as its last act, so
    // the worker can tell a finished thread from a running one and join only
    // the former — reaping must never block the worker, which is the whole
    // reason the inference was abandoned in the first place.
    struct AbandonedInference
    {
        std::thread thread;
        std::shared_ptr<std::atomic<bool>> done;
    };
    std::mutex abandoned_mutex_;
    std::vector<AbandonedInference> abandoned_;

    /// Inferences started but not yet finished. Used to refuse a new one
    /// while too many are still running, so a persistently slow engine
    /// degrades to "no result" rather than to an ever-growing thread count.
    std::atomic<int32_t> inflight_{0};

    /// How many abandoned inferences may be outstanding before the worker
    /// stops starting new ones. Small: each holds an ONNX Runtime session's
    /// worth of working memory, and if this many have timed out in a row the
    /// engine is not going to answer the next one either.
    static constexpr int32_t kMaxInflightInferences = 1;

    /// Join finished abandoned threads. Cheap, called from the worker.
    void reapAbandoned();

    CompletionCallback on_complete_;
    ResultPostProcessor post_process_;
};

} // namespace Kaiwa::OCR
