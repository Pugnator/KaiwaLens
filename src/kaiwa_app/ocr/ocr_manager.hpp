#pragma once
/// @file ocr_manager.hpp
/// @brief Singleton OCR manager — owns the engine instance and a dedicated worker thread.

#include "ocr_engine.hpp"
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <future>
#include <memory>
#include <mutex>
#include <thread>

#ifdef KAIWA_HAS_PADDLEOCR
#include <opencv2/core.hpp>
#endif

// Forward-declare
namespace Settings
{
    class SettingsManager;
}

namespace Kaiwa::OCR
{

    /// Thread-safe OCR manager.
    ///
    /// Replaces global `ocrids` map, `OCRProcessor` singleton, and the detached
    /// poller thread with a clean, owned worker thread and condition-variable queue.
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
        static OCRManager &get();

        /// Start the worker thread and create the engine from settings.
        void start(const Settings::SettingsManager &settings);

        /// Signal the worker thread to stop and join it.
        void stop();

#ifdef KAIWA_HAS_PADDLEOCR
        /// Submit a captured image for OCR processing.
        void submitCapture(cv::Mat image, double x, double y, double w, double h);
#endif

        /// Whether a result is available for the UI to consume.
        bool hasResult() const { return has_result_.load(std::memory_order_acquire); }

        /// Pop the latest result (clears the stored result).
        OCREngineResult popResult();

        /// Capture region info (for overlay positioning).
        struct CaptureRegion
        {
            double x = 0, y = 0, w = 0, h = 0;
        };
        CaptureRegion lastCaptureRegion() const;

        /// Engine status queries.
        std::string engineName() const;
        bool isReady() const;
        bool isProcessing() const { return processing_.load(std::memory_order_acquire); }

        /// Cancel the current OCR operation (if any). Safe to call from any thread.
        void cancel();

        /// Recreate the engine from current settings on the worker thread —
        /// used after a runtime model update (#281) so new models load without
        /// an app restart. Safe to call from any thread.
        void requestEngineReload();

        /// Maximum time to wait for a single OCR inference before giving up.
        void setTimeoutMs(int ms) { timeout_ms_.store(ms, std::memory_order_relaxed); }
        int timeoutMs() const { return timeout_ms_.load(std::memory_order_relaxed); }

        /// Runtime OCR tuning (PaddleOCR only; no-ops for other engines).
        void setDetThreshold(float t);
        void setRecThreshold(float t);
        void setMaxSide(int s);
        float detThreshold() const;
        float recThreshold() const;
        int   maxSide() const;

        /// Callback invoked on the worker thread when OCR completes.
        /// The UI can use this to set KaiwaMode::OCR_result (via atomic).
        using CompletionCallback = std::function<void()>;
        void setCompletionCallback(CompletionCallback cb) { on_complete_ = std::move(cb); }

        /// Hook invoked on the worker thread with the fresh result, before it is
        /// published to the UI. Use it for work that would otherwise have to run
        /// on the render thread between frames (e.g. tokenizing the recognised
        /// text for display).
        using ResultPostProcessor = std::function<void(OCREngineResult &)>;
        void setResultPostProcessor(ResultPostProcessor cb) { post_process_ = std::move(cb); }

    private:
        OCRManager() = default;
        ~OCRManager();

        OCRManager(const OCRManager &) = delete;
        OCRManager &operator=(const OCRManager &) = delete;

        void workerLoop();

        // Engine. shared_ptr so an abandoned (timed-out) inference thread keeps
        // the engine alive until it finishes — stop()/reload must not free it
        // out from under that thread (#279).
        std::shared_ptr<IOCREngine> engine_;

        // Worker thread
        std::thread worker_;
        std::mutex mutex_;
        std::condition_variable cv_;
        std::atomic<bool> running_{false};
        std::atomic<bool> processing_{false};
        std::atomic<bool> cancelled_{false};
        std::atomic<bool> reload_requested_{false};
        std::atomic<int> timeout_ms_{5000}; // default 5 s

        // Pending capture (single-slot queue: latest capture wins)
#ifdef KAIWA_HAS_PADDLEOCR
        cv::Mat pending_image_;
#endif
        CaptureRegion pending_region_;
        bool has_pending_ = false;

        // Result
        OCREngineResult result_;
        CaptureRegion result_region_;
        std::atomic<bool> has_result_{false};

        CompletionCallback on_complete_;
        ResultPostProcessor post_process_;
    };

} // namespace Kaiwa::OCR
