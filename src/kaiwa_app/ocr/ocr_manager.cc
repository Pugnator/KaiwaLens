/// @file ocr_manager.cc
/// @brief OCR manager singleton implementation.

#include "ocr_manager.hpp"

#include <chrono>
#ifdef KAIWA_HAS_PADDLEOCR
#include <opencv2/imgproc.hpp>
#endif
#include "ocr_engine_factory.hpp"
#include "ocr/ocr_log.hpp"
#include "settings/manager.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "paddleocr_engine.hpp"
#endif

namespace Kaiwa::OCR
{

OCRManager &OCRManager::get()
{
    static OCRManager instance;
    return instance;
}

OCRManager::~OCRManager()
{
    stop();
}

void OCRManager::start(const Settings::SettingsManager &settings)
{
    if (running_.load())
    {
        LOG_WARN("OCRManager already running\n");
        return;
    }

    engine_ = createEngine(settings);
    if (!engine_)
    {
        LOG_INFO("OCR engine is disabled\n");
        return;
    }

    timeout_ms_.store(settings.getInt("ocr.timeout_ms", 5000), std::memory_order_relaxed);

    running_.store(true);
    worker_ = std::thread(&OCRManager::workerLoop, this);
    LOG_INFO("OCRManager started with engine: {}\n", engine_->name());
}

void OCRManager::stop()
{
    if (!running_.load())
    {
        return;
    }

    cancel(); // cancel any pending inference

    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_.store(false);
    }
    cv_.notify_all();

    if (worker_.joinable())
    {
        worker_.join();
    }

    engine_.reset();
    LOG_INFO("OCRManager stopped\n");
}

#ifdef KAIWA_HAS_PADDLEOCR
void OCRManager::submitCapture(cv::Mat image, double x, double y, double w, double h)
{
    if (!engine_ || !running_.load())
    {
        LOG_WARN("OCRManager: cannot submit — not running\n");
        return;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_image_ = std::move(image);
        pending_region_ = {x, y, w, h};
        has_pending_ = true;
    }
    cv_.notify_one();
    LOG_DEBUG("OCRManager: capture submitted ({:.0f}x{:.0f} at {:.0f},{:.0f})\n", w, h, x, y);
}
#endif

OCREngineResult OCRManager::popResult()
{
    std::lock_guard<std::mutex> lock(mutex_);
    has_result_.store(false, std::memory_order_release);
    return std::move(result_);
}

OCRManager::CaptureRegion OCRManager::lastCaptureRegion() const
{
    // No lock needed — reads are atomic-ish for POD; results are only read
    // after has_result_ is true (which provides the ordering).
    return result_region_;
}

std::string OCRManager::engineName() const
{
    return engine_ ? engine_->name() : "none";
}

bool OCRManager::isReady() const
{
    return engine_ && engine_->isReady();
}

// ── Runtime OCR parameter forwarding ──────────────────────────
void OCRManager::setDetThreshold(float t)
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        p->setDetThreshold(t);
    }
#else
    (void)t;
#endif
}
void OCRManager::setRecThreshold(float t)
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        p->setRecThreshold(t);
    }
#else
    (void)t;
#endif
}
void OCRManager::setMaxSide(int s)
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        p->setMaxSide(s);
    }
#else
    (void)s;
#endif
}
float OCRManager::detThreshold() const
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        return p->config().det_thresh;
    }
#endif
    return 0.3f;
}
float OCRManager::recThreshold() const
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        return p->config().rec_thresh;
    }
#endif
    return 0.3f;
}
int OCRManager::maxSide() const
{
#ifdef KAIWA_HAS_PADDLEOCR
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine_.get()))
    {
        return p->config().max_side;
    }
#endif
    return 960;
}

void OCRManager::requestEngineReload()
{
    reload_requested_.store(true, std::memory_order_release);
    cv_.notify_all();
}

void OCRManager::cancel()
{
    cancelled_.store(true, std::memory_order_release);
    // clear pending so the worker doesn't pick up a stale capture
    {
        std::lock_guard<std::mutex> lock(mutex_);
        has_pending_ = false;
    }
    cv_.notify_all();
}

namespace
{
/// One throwaway inference, so the user's first capture is not the one that
/// pays for it.
///
/// Loading a model is not running one: ONNX Runtime allocates its arenas and
/// completes graph setup on the first Run(), which is measurable enough that
/// tst_e2e_latency discards a recognize() before it starts timing. The image
/// carries drawn glyphs rather than being blank, because a blank frame gives
/// detection nothing to find and the recognition model would never run.
void warmUpEngine(Kaiwa::OCR::IOCREngine &engine)
{
#ifdef KAIWA_HAS_PADDLEOCR
    const auto started = std::chrono::steady_clock::now();
    cv::Mat canvas(96, 320, CV_8UC3, cv::Scalar(255, 255, 255));
    cv::putText(canvas, "Aa12", cv::Point(8, 64), cv::FONT_HERSHEY_SIMPLEX, 2.0, cv::Scalar(0, 0, 0), 4);
    const auto result = engine.recognize(canvas);
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
    // Logged, not asserted: what matters is that the cost was paid here. An
    // empty result is fine - the first Run() happened either way.
    LOG_INFO("OCRManager: warm-up inference {} ms, {} region(s)\n", ms, result.items.size());
#else
    (void)engine;
#endif
}
} // namespace

void OCRManager::workerLoop()
{
    LOG_DEBUG("OCRManager worker thread started\n");

    // Load models before serving requests: doing it lazily inside the first
    // recognize() charges the load to that capture's inference timeout, so a
    // cold first capture could time out and silently produce nothing.
    if (engine_)
    {
        if (engine_->init())
        {
            LOG_INFO("OCRManager: engine ready ({})\n", engine_->name());
            warmUpEngine(*engine_);
        }
        else
        {
            LOG_WARN("OCRManager: engine warm-up failed — OCR unavailable\n");
        }
    }

    while (running_.load())
    {
        // Wait for work
#ifdef KAIWA_HAS_PADDLEOCR
        cv::Mat image;
#endif
        CaptureRegion region;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock, [this]
                     { return has_pending_ || reload_requested_.load(std::memory_order_acquire) || !running_.load(); });

            if (!running_.load())
            {
                break;
            }

            // Runtime model update (#281): rebuild the engine from current
            // settings so the freshly swapped model files get loaded.
            if (reload_requested_.exchange(false, std::memory_order_acq_rel))
            {
                lock.unlock();
                LOG_INFO("OCRManager: reloading engine after model update\n");
                engine_ = createEngine(Settings::SettingsManager::get());
                if (engine_ && engine_->init())
                {
                    LOG_INFO("OCRManager: engine ready ({})\n", engine_->name());
                }
                else
                {
                    LOG_WARN("OCRManager: engine reload failed — OCR unavailable\n");
                }
                continue;
            }
            if (!has_pending_)
            {
                continue;
            }

#ifdef KAIWA_HAS_PADDLEOCR
            image = std::move(pending_image_);
#endif
            region = pending_region_;
            has_pending_ = false;
        }

        // Run OCR
        processing_.store(true, std::memory_order_release);
        cancelled_.store(false, std::memory_order_release);

#ifdef KAIWA_HAS_PADDLEOCR
        OCREngineResult ocr_result;
        if (engine_)
        {
            // Run inference on a detached thread via packaged_task (not
            // std::async, whose future blocks in its destructor) and own
            // the image + engine inside the task. On timeout the worker
            // abandons it and stays responsive for the next capture; the
            // orphan finishes on its own and its result is discarded
            // (#279).
            auto engine = engine_;
            auto task = std::make_shared<std::packaged_task<OCREngineResult()>>(
                [engine, img = std::move(image)]() mutable { return engine->recognize(img); });
            auto future = task->get_future();
            std::thread([task] { (*task)(); }).detach();

            auto deadline = std::chrono::milliseconds(timeout_ms_.load());
            if (future.wait_for(deadline) == std::future_status::ready)
            {
                if (!cancelled_.load(std::memory_order_acquire))
                {
                    ocr_result = future.get();
                }
                else
                {
                    LOG_WARN("OCRManager: inference cancelled\n");
                }
            }
            else
            {
                LOG_WARN("OCRManager: inference timed out after {} ms — abandoning it\n", timeout_ms_.load());
            }
        }
#else
        OCREngineResult ocr_result;
        LOG_WARN("OCR capture submitted but KAIWA_HAS_PADDLEOCR not defined\n");
#endif

        // Print detected text to console
        for (const auto &item : ocr_result.items)
        {
            LOG_INFO("[OCR] {}\n", item.text);
        }

        // Prepare the result for display here rather than on the render
        // thread, which would stall the UI between frames.
        if (post_process_)
        {
            post_process_(ocr_result);
        }

        // Store result
        {
            std::lock_guard<std::mutex> lock(mutex_);
            result_ = std::move(ocr_result);
            result_region_ = region;
            has_result_.store(true, std::memory_order_release);
        }

        processing_.store(false, std::memory_order_release);

        // Notify completion (e.g., to set KaiwaMode::OCR_result)
        if (on_complete_)
        {
            on_complete_();
        }
    }

    LOG_DEBUG("OCRManager worker thread exiting\n");
}

} // namespace Kaiwa::OCR
