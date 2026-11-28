/// @file ocr_manager.cc
/// @brief OCR manager singleton implementation.

#include "ocr_manager.hh"

#include <cstdint>
#include <algorithm>
#include <chrono>
#ifdef KAIWA_HAS_PADDLEOCR
#endif
#include "ocr_engine_factory.hh"
#include "ocr/ocr_log.hh"
#include "settings/manager.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "paddleocr_engine.hh"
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

    // Named type, not auto: createEngine hands back a unique_ptr and the
    // conversion to shared_ptr has to happen here, before the store().
    std::shared_ptr<IOCREngine> engine = createEngine(settings);
    if (!engine)
    {
        LOG_INFO("OCR engine is disabled\n");
        return;
    }
    launch(engine, settings.getInt("ocr.timeout_ms", 5000));
}

void OCRManager::startWithEngine(std::shared_ptr<IOCREngine> engine, int32_t timeoutMs)
{
    if (running_.load() || !engine)
    {
        return;
    }
    launch(std::move(engine), timeoutMs);
}

void OCRManager::launch(std::shared_ptr<IOCREngine> engine, int32_t timeoutMs)
{
    engine_.store(engine);
    timeout_ms_.store(timeoutMs, std::memory_order_relaxed);

    running_.store(true);
    worker_ = std::thread(&OCRManager::workerLoop, this);
    LOG_INFO("OCRManager started with engine: {}\n", engine->name());
}

void OCRManager::stop()
{
    if (!running_.load())
    {
        return;
    }

    cancel(); // cancel any pending inference

    std::stop_source active;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        running_.store(false);
        active = active_stop_;
        background_.clear();
    }
    active.request_stop();
    cv_.notify_all();

    if (worker_.joinable())
    {
        worker_.join();
    }

    // Join any inference the worker abandoned after a timeout. One of these
    // may still be inside ONNX Runtime with the engine held alive by its own
    // shared_ptr copy; returning from stop() while that is true means the
    // process can start tearing down runtime state underneath it. Waiting is
    // the only correct answer, and by construction there are at most
    // kMaxInflightInferences of them.
    {
        std::vector<AbandonedInference> pending;
        {
            std::lock_guard<std::mutex> lock(abandoned_mutex_);
            pending.swap(abandoned_);
        }
        if (!pending.empty())
        {
            LOG_INFO("OCRManager: waiting for {} abandoned inference(s) to finish\n", pending.size());
        }
        for (auto &a : pending)
        {
            if (a.thread.joinable())
            {
                a.thread.join();
            }
        }
    }

    engine_.store(nullptr);
    LOG_INFO("OCRManager stopped\n");
}

void OCRManager::reapAbandoned()
{
    std::lock_guard<std::mutex> lock(abandoned_mutex_);
    std::erase_if(abandoned_,
                  [](AbandonedInference &a)
                  {
                      // Only join what has already finished: join() on a
                      // still-running inference would block the worker,
                      // which is exactly what abandoning it avoided.
                      if (!a.done->load(std::memory_order_acquire))
                      {
                          return false;
                      }
                      if (a.thread.joinable())
                      {
                          a.thread.join();
                      }
                      return true;
                  });
}

#ifdef KAIWA_HAS_PADDLEOCR
void OCRManager::submitCapture(Raster::Image image, double x, double y, double w, double h, Purpose purpose,
                               int32_t side)
{
    if (!engine_.load() || !running_.load())
    {
        LOG_WARN("OCRManager: cannot submit — not running\n");
        return;
    }

    const int32_t effectiveSide = side > 0 ? (std::max)(480, side) : maxSide();
    std::stop_source superseded(std::nostopstate);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_foreground_ && (active_purpose_ == Purpose::Capture || purpose == Purpose::Capture))
        {
            superseded = active_stop_;
        }
        pending_image_ = std::move(image);
        pending_ = {{}, {x, y, w, h}, ++generation_, Clock::now()};
        pending_.purpose = purpose;
        pending_.maxSide = effectiveSide;
        has_pending_ = true;
    }
    superseded.request_stop();
    cv_.notify_one();
    LOG_DEBUG("OCRManager: capture submitted ({:.0f}x{:.0f} at {:.0f},{:.0f})\n", w, h, x, y);
}

void OCRManager::submitBackground(uint64_t id, Raster::Image image, double x, double y, double w, double h)
{
    if (!engine_.load() || !running_.load())
    {
        return;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        background_.push_back({id, std::move(image), {x, y, w, h}});
    }
    cv_.notify_one();
}

bool OCRManager::withdrawBackground(uint64_t id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    return std::erase_if(background_, [id](const BackgroundJob &j) { return j.id == id; }) > 0;
}

void OCRManager::setBackgroundCallback(BackgroundCallback cb)
{
    std::lock_guard<std::mutex> lock(mutex_);
    on_background_ = std::move(cb);
}
#endif

OCRManager::CaptureResult OCRManager::popResult()
{
    std::lock_guard<std::mutex> lock(mutex_);
    has_result_.store(false, std::memory_order_release);
    consumed_region_ = result_.region;
    return std::move(result_);
}

OCRManager::CaptureRegion OCRManager::lastCaptureRegion() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return consumed_region_;
}

std::string OCRManager::engineName() const
{
    auto engine = engine_.load();
    return engine ? engine->name() : "none";
}

std::string OCRManager::executionProvider() const
{
    auto engine = engine_.load();
    return engine ? engine->executionProvider() : "none";
}

std::string OCRManager::gpuProvider() const
{
    auto engine = engine_.load();
    return engine ? engine->gpuProvider() : std::string();
}

bool OCRManager::isReady() const
{
    auto engine = engine_.load();
    return engine && engine->isReady();
}

bool OCRManager::modelsMissing() const
{
    auto engine = engine_.load();
    return engine && !engine->isReady() && engine->modelsMissing();
}

// ── Runtime OCR parameter forwarding ──────────────────────────
//
// Every one of these loads the shared_ptr into a local first. Holding that
// copy is what keeps the engine alive for the duration of the call: a reload
// on the worker thread can swap engine_ at any moment, and `engine_.load()`
// used inline would leave the returned raw pointer dangling the instant the
// last other reference went away.
void OCRManager::setDetThreshold(float t)
{
#ifdef KAIWA_HAS_PADDLEOCR
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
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
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
    {
        p->setRecThreshold(t);
    }
#else
    (void)t;
#endif
}
void OCRManager::setMaxSide(int32_t s)
{
#ifdef KAIWA_HAS_PADDLEOCR
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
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
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
    {
        return p->detThreshold();
    }
#endif
    return 0.3f;
}
float OCRManager::recThreshold() const
{
#ifdef KAIWA_HAS_PADDLEOCR
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
    {
        return p->recThreshold();
    }
#endif
    return 0.3f;
}
int32_t OCRManager::maxSide() const
{
#ifdef KAIWA_HAS_PADDLEOCR
    auto engine = engine_.load();
    if (auto *p = dynamic_cast<PaddleOCREngine *>(engine.get()))
    {
        return p->maxSide();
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
    std::stop_source active(std::nostopstate);
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_foreground_)
        {
            active = active_stop_;
        }
        ++cancel_epoch_;
        has_pending_ = false;
        has_result_.store(false, std::memory_order_release);
    }
    active.request_stop();
    cv_.notify_all();
}

#ifdef KAIWA_HAS_PADDLEOCR
std::optional<OCREngineResult> OCRManager::infer(Raster::Image image, std::stop_source stop, int32_t side, bool quiet)
{
    OCREngineResult result;
    if (stop.stop_requested())
    {
        return std::nullopt;
    }
    const OCRRequest request{side, stop.get_token(), quiet};
    reapAbandoned();
    auto engine = engine_.load();
    if (engine && inflight_.load(std::memory_order_acquire) >= kMaxInflightInferences)
    {
        // Every slot is occupied by an inference that already blew its
        // deadline. Starting another would add a thread and an ONNX
        // Runtime working set to a pile that is evidently not draining.
        LOG_WARN("OCRManager: {} inference(s) still running past their deadline — skipping this capture\n",
                 inflight_.load(std::memory_order_acquire));
        engine.reset();
    }
    if (engine)
    {
        // Run inference on a separate thread via packaged_task (not
        // std::async, whose future blocks in its destructor) and own
        // the image + engine inside the task. On timeout the worker
        // abandons it and stays responsive for the next capture; the
        // orphan finishes on its own and its result is discarded
        // (#279).
        //
        // The thread is kept rather than detached, so stop() can wait
        // for it: the task holds a shared_ptr to the engine, and the
        // process must not tear ONNX Runtime down around a live Run()
        // (#F03).
        auto done = std::make_shared<std::atomic<bool>>(false);
        inflight_.fetch_add(1, std::memory_order_acq_rel);
        auto task = std::make_shared<std::packaged_task<OCREngineResult()>>(
            [engine, request, img = std::move(image)]() mutable { return engine->recognize(img.view(), request); });
        auto future = task->get_future();
        std::thread runner(
            [this, task, done]
            {
                (*task)();
                inflight_.fetch_sub(1, std::memory_order_acq_rel);
                done->store(true, std::memory_order_release);
            });

        const auto deadline = Clock::now() + std::chrono::milliseconds(timeout_ms_.load());
        auto status = future.wait_for(std::chrono::milliseconds(0));
        while (status != std::future_status::ready && !stop.stop_requested() && Clock::now() < deadline)
        {
            status = future.wait_until((std::min)(deadline, Clock::now() + std::chrono::milliseconds(10)));
        }
        const bool cancelled = stop.stop_requested();
        const bool timedOut = status != std::future_status::ready && !cancelled;
        if (cancelled || timedOut)
        {
            stop.request_stop(); // reaches each ONNX Run and the between-stage checks
            status = future.wait_for(std::chrono::milliseconds(10));
        }
        if (status == std::future_status::ready)
        {
            runner.join();
            if (!cancelled && !timedOut)
            {
                result = future.get();
            }
        }
        else
        {
            // A provider may not stop inside a kernel. Keep ownership and do
            // not start another inference until this one has actually ended.
            std::lock_guard<std::mutex> lock(abandoned_mutex_);
            abandoned_.push_back({std::move(runner), std::move(done)});
        }
        if (timedOut)
        {
            LOG_WARN("OCRManager: inference deadline reached; cancellation requested\n");
        }
        if (cancelled)
        {
            return std::nullopt;
        }
    }
    return result;
}
#endif

void OCRManager::runBackground(BackgroundJob job, const BackgroundCallback &deliver, std::stop_source stop)
{
    // The run's own failures end this job, not the worker (as a capture's do).
    OCREngineResult result;
    try
    {
        // Quiet, and no per-result logging here either: what is on the screen
        // stays off the disk and out of the log (spec 067 FR-017), at any level.
        result = infer(std::move(job.image), stop, 0, /*quiet=*/true).value_or(OCREngineResult{});
        if (!stop.stop_requested() && post_process_)
        {
            post_process_(result);
        }
    }
    catch (const std::exception &e)
    {
        LOG_ERROR("OCRManager: a background read failed: {}\n", e.what());
        result = OCREngineResult{};
    }
    catch (...)
    {
        LOG_ERROR("OCRManager: a background read failed with an error of an unknown kind\n");
        result = OCREngineResult{};
    }
    if (deliver && running_.load())
    {
        deliver(job.id, std::move(result), job.region);
    }
}

void OCRManager::workerLoop()
{
    LOG_DEBUG("OCRManager worker thread started\n");

    // Load models before serving requests: doing it lazily inside the first
    // recognize() charges the load to that capture's inference timeout, so a
    // cold first capture could time out and silently produce nothing.
    try
    {
        if (auto engine = engine_.load())
        {
            if (engine->init())
            {
                LOG_INFO("OCRManager: engine ready ({})\n", engine->name());
                warmUpEngine(*engine);
            }
            else
            {
                LOG_WARN("OCRManager: engine warm-up failed — OCR unavailable\n");
            }
        }
    }
    catch (const std::exception &e)
    {
        // OCR is unavailable; the program goes on without it.
        LOG_ERROR("OCRManager: the engine could not start: {}\n", e.what());
        engine_.store(nullptr);
    }

    while (running_.load())
    {
        // Wait for work
#ifdef KAIWA_HAS_PADDLEOCR
        Raster::Image image;
#endif
        CaptureResult capture;
        std::stop_source stop;
        uint64_t cancelEpoch = 0;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait(lock,
                     [this]
                     {
                         return has_pending_ || !background_.empty() ||
                                reload_requested_.load(std::memory_order_acquire) || !running_.load();
                     });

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
                // Build and initialise the replacement before publishing it.
                // Storing first and initialising through engine_ would let
                // the UI thread observe a half-loaded engine, and isReady()
                // would answer for the new one while the old one was still
                // the last thing that worked.
                try
                {
                    std::shared_ptr<IOCREngine> engine = createEngine(Settings::SettingsManager::get());
                    if (engine && engine->init())
                    {
                        LOG_INFO("OCRManager: engine ready ({})\n", engine->name());
                        engine_.store(engine);
                    }
                    else
                    {
                        LOG_WARN("OCRManager: engine reload failed — OCR unavailable\n");
                        engine_.store(nullptr);
                    }
                }
                catch (const std::exception &e)
                {
                    LOG_ERROR("OCRManager: engine reload failed: {} — OCR unavailable\n", e.what());
                    engine_.store(nullptr);
                }
                continue;
            }
            if (!has_pending_)
            {
                // The foreground slot is empty: the background lane's turn.
                // Checked here, between runs, so a capture that arrives
                // meanwhile waits for this one run and no more (R7).
                if (!background_.empty())
                {
                    BackgroundJob job = std::move(background_.front());
                    background_.pop_front();
                    BackgroundCallback deliver = on_background_;
                    active_stop_ = stop;
                    active_foreground_ = false;
                    lock.unlock();
                    runBackground(std::move(job), deliver, stop);
                }
                continue;
            }

#ifdef KAIWA_HAS_PADDLEOCR
            image = std::move(pending_image_);
#endif
            capture = std::move(pending_);
            capture.startedAt = Clock::now();
            active_stop_ = stop;
            active_foreground_ = true;
            active_purpose_ = capture.purpose;
            cancelEpoch = cancel_epoch_;
            has_pending_ = false;
        }

        // Run OCR
        processing_.store(true, std::memory_order_release);

        // One capture that fails - an engine error, a model file gone, a
        // result the post-processing cannot handle - is that capture's
        // failure: it shows nothing, and the worker takes the next one. It
        // must not end the program (owner, 2026-09-28).
        OCREngineResult ocr_result;
        try
        {
#ifdef KAIWA_HAS_PADDLEOCR
            auto answer = infer(std::move(image), stop, capture.maxSide);
            if (!answer)
            {
                processing_.store(false, std::memory_order_release);
                continue;
            }
            ocr_result = std::move(*answer);
#else
            LOG_WARN("OCR capture submitted but KAIWA_HAS_PADDLEOCR not defined\n");
#endif

            // Print detected text to console
            for (const auto &item : ocr_result.items)
            {
                LOG_INFO("[OCR] {}\n", item.text);
            }

            // Watch only uses raw text. It analyzes the accepted line once,
            // after stability filtering. Superseded captures need no analysis.
            bool current;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                current = (capture.purpose != Purpose::Capture || capture.generation == generation_) &&
                          cancelEpoch == cancel_epoch_ && !stop.stop_requested();
            }
            if (capture.purpose != Purpose::Watch && current && post_process_)
            {
                post_process_(ocr_result);
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("OCRManager: this capture failed: {}\n", e.what());
            ocr_result = OCREngineResult{};
        }
        catch (...)
        {
            LOG_ERROR("OCRManager: this capture failed with an error of an unknown kind\n");
            ocr_result = OCREngineResult{};
        }

        // Store result
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!running_.load() || cancelEpoch != cancel_epoch_ ||
                ((capture.purpose == Purpose::Capture || pending_.purpose == Purpose::Capture) &&
                 capture.generation != generation_))
            {
                processing_.store(false, std::memory_order_release);
                continue;
            }
            capture.result = std::move(ocr_result);
            capture.completedAt = Clock::now();
            result_ = std::move(capture);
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
