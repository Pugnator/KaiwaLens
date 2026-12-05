/**
 * @file tst_ocr_manager_lanes.cc
 * @brief The recogniser's two lanes (spec 067, T008, research R7): the
 * foreground slot of a capture or a Watch frame, and the background lane the
 * screen text cache reads through. A fake engine records what it is asked and
 * can hold a read open, so the order is what the test sees.
 */

#include <gtest/gtest.h>

#include "ocr/ocr_manager.hh"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <future>
#include <mutex>
#include <optional>
#include <thread>
#include <vector>

using namespace Kaiwa::OCR;
using namespace std::chrono_literals;

namespace
{

/// An image whose width names it.
Raster::Image tagged(int32_t tag)
{
    return Raster::Image(tag, 8, 3);
}

class FakeEngine : public IOCREngine
{
  public:
    OCREngineResult recognize(const Raster::ImageView &image) override
    {
        {
            std::unique_lock<std::mutex> lock(mutex_);
            calls_.push_back(image.width);
            changed_.notify_all();
            if (image.width == holdTag_)
            {
                changed_.wait(lock, [this] { return !holding_; });
            }
        }
        OCREngineResult result;
        OCRTextResult item;
        item.text = "t" + std::to_string(image.width);
        result.items.push_back(item);
        return result;
    }

    OCREngineResult recognize(const Raster::ImageView &image, const OCRRequest &request) override
    {
        lastSide.store(request.maxSide);
        {
            std::lock_guard<std::mutex> lock(mutex_);
            quiet_.emplace_back(image.width, request.quiet);
        }
        std::stop_callback cancelled(request.stop,
                                     [this]
                                     {
                                         ++cancellations;
                                         if (cooperative.load())
                                         {
                                             release();
                                         }
                                     });
        return recognize(image);
    }
    std::atomic<int32_t> lastSide{0};
    std::atomic<int> cancellations{0};
    std::atomic<bool> cooperative{false};

    OCREngineResult recognizeRaw(const uint8_t *, int32_t, int32_t, int32_t) override
    {
        return {};
    }
    std::string name() const override
    {
        return "fake";
    }
    bool isReady() const override
    {
        return true;
    }

    /// The next read of an image with this tag stays open until release().
    void hold(int32_t tag)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        holdTag_ = tag;
        holding_ = true;
    }
    void release()
    {
        {
            std::lock_guard<std::mutex> lock(mutex_);
            holding_ = false;
        }
        changed_.notify_all();
    }

    bool waitForCall(int32_t tag, std::chrono::milliseconds limit = 3000ms)
    {
        std::unique_lock<std::mutex> lock(mutex_);
        return changed_.wait_for(lock, limit, [&] { return has(tag); });
    }

    /// The tags seen, warm-up (320 wide) left out.
    /// Whether the read of the image @p tag wide was asked to be quiet; nullopt: not read.
    std::optional<bool> wasQuiet(int32_t tag)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (const auto &[width, quiet] : quiet_)
        {
            if (width == tag)
            {
                return quiet;
            }
        }
        return std::nullopt;
    }

    std::vector<int32_t> calls()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        std::vector<int32_t> out;
        for (int32_t c : calls_)
        {
            if (c != 320)
            {
                out.push_back(c);
            }
        }
        return out;
    }

  private:
    bool has(int32_t tag) const
    {
        for (int32_t c : calls_)
        {
            if (c == tag)
            {
                return true;
            }
        }
        return false;
    }

    std::mutex mutex_;
    std::condition_variable changed_;
    std::vector<int32_t> calls_;
    std::vector<std::pair<int32_t, bool>> quiet_; ///< each read's width, and whether it was asked to be quiet
    int32_t holdTag_ = -1;
    bool holding_ = false;
};

template <typename Pred> bool waitUntil(Pred pred, std::chrono::milliseconds limit = 3000ms)
{
    const auto end = std::chrono::steady_clock::now() + limit;
    while (!pred())
    {
        if (std::chrono::steady_clock::now() > end)
        {
            return false;
        }
        std::this_thread::sleep_for(2ms);
    }
    return true;
}

/// Starts the manager on a fake engine and stops it again on scope exit.
struct Lanes
{
    std::shared_ptr<FakeEngine> engine = std::make_shared<FakeEngine>();
    std::atomic<int32_t> done{0};
    std::mutex mutex;
    std::vector<uint64_t> ids;

    explicit Lanes(int32_t timeoutMs = 5000)
    {
        auto &manager = OCRManager::get();
        manager.setBackgroundCallback(
            [this](uint64_t id, OCREngineResult &&, const OCRManager::CaptureRegion &)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    ids.push_back(id);
                }
                done.fetch_add(1);
            });
        manager.startWithEngine(engine, timeoutMs);
        // The warm-up read is the first thing the worker does.
        EXPECT_TRUE(waitUntil([this] { return engine->waitForCall(320, 10ms); }))
            << "the worker's warm-up read never came";
        // The manager outlives each test; a result left by the last one is not this one's.
        if (manager.hasResult())
        {
            manager.popResult();
        }
    }
    ~Lanes()
    {
        engine->release();
        OCRManager::get().stop();
        OCRManager::get().setBackgroundCallback(nullptr);
        OCRManager::get().setResultPostProcessor(nullptr);
        OCRManager::get().setCompletionCallback(nullptr);
    }
};

} // namespace

TEST(OcrManagerLanes, AForegroundSubmissionWaitsForNoBackgroundJobBeyondTheOneRunning)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    lanes.engine->hold(11);

    manager.submitBackground(1, tagged(11), 0, 0, 11, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(11)); // running, held open
    manager.submitBackground(2, tagged(12), 0, 0, 12, 8);
    manager.submitBackground(3, tagged(13), 0, 0, 13, 8);
    manager.submitCapture(tagged(21), 0, 0, 21, 8);

    lanes.engine->release();
    ASSERT_TRUE(waitUntil([&] { return lanes.done.load() == 3 && manager.hasResult(); }));

    // The one that was running finished, then the foreground, then the rest.
    EXPECT_EQ(lanes.engine->calls(), (std::vector<int32_t>{11, 21, 12, 13}));
}

TEST(OcrManagerLanes, BackgroundJobsNeverRunWhileTheForegroundSlotHoldsWork)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    lanes.engine->hold(11);

    manager.submitBackground(1, tagged(11), 0, 0, 11, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(11));
    manager.submitBackground(2, tagged(12), 0, 0, 12, 8);
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    lanes.engine->release();

    ASSERT_TRUE(waitUntil([&] { return lanes.done.load() == 2; }));
    const auto calls = lanes.engine->calls();
    ASSERT_EQ(calls.size(), 3u);
    EXPECT_EQ(calls[1], 21); // never 12 before the capture
}

TEST(OcrManagerLanes, AWaitingBackgroundJobCanBeWithdrawn)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    lanes.engine->hold(11);

    manager.submitBackground(1, tagged(11), 0, 0, 11, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(11));
    manager.submitBackground(2, tagged(12), 0, 0, 12, 8);

    EXPECT_TRUE(manager.withdrawBackground(2));
    EXPECT_FALSE(manager.withdrawBackground(1)); // already running
    lanes.engine->release();

    ASSERT_TRUE(waitUntil([&] { return lanes.done.load() == 1; }));
    std::this_thread::sleep_for(50ms);
    EXPECT_EQ(lanes.engine->calls(), (std::vector<int32_t>{11}));
}

TEST(OcrManagerLanes, TheForegroundStillKeepsOnlyTheLatestSubmission)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    lanes.engine->hold(11);

    manager.submitBackground(1, tagged(11), 0, 0, 11, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(11));
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    manager.submitCapture(tagged(22), 5, 6, 22, 8);
    lanes.engine->release();

    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_EQ(lanes.engine->calls(), (std::vector<int32_t>{11, 22}));
    const auto region = manager.popResult().region;
    EXPECT_EQ(region.x, 5);
    EXPECT_EQ(region.w, 22);
}

TEST(OcrManagerLanes, AResultKeepsItsGeometryWhenTheNextCaptureFinishes)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.submitCapture(tagged(21), 10, 20, 21, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    const auto first = manager.popResult();
    manager.submitCapture(tagged(22), 100, 200, 22, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));

    ASSERT_EQ(first.result.items.size(), 1u);
    EXPECT_EQ(first.result.items.front().text, "t21");
    EXPECT_EQ(first.region.x, 10);
    EXPECT_EQ(manager.lastCaptureRegion().x, 10); // the displayed capture
    const auto second = manager.popResult();
    ASSERT_EQ(second.result.items.size(), 1u);
    EXPECT_EQ(second.result.items.front().text, "t22");
    EXPECT_EQ(second.region.x, 100);
    EXPECT_EQ(manager.lastCaptureRegion().x, 100);
    EXPECT_GT(second.generation, first.generation);
    EXPECT_LE(first.submittedAt, first.startedAt);
    EXPECT_LE(first.startedAt, first.completedAt);
    EXPECT_LE(first.completedAt, second.submittedAt);
    EXPECT_LE(second.submittedAt, second.startedAt);
    EXPECT_LE(second.startedAt, second.completedAt);
}

TEST(OcrManagerLanes, WatchUsesItsOwnResolutionAndSkipsDisplayAnalysis)
{
    std::atomic<int> analyzed{0};
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.setResultPostProcessor([&](OCREngineResult &) { ++analyzed; });
    manager.submitCapture(tagged(21), 0, 0, 21, 8, OCRManager::Purpose::Watch, 480);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    auto watch = manager.popResult();
    EXPECT_EQ(lanes.engine->lastSide.load(), 480);
    EXPECT_EQ(watch.maxSide, 480);
    EXPECT_EQ(watch.purpose, OCRManager::Purpose::Watch);
    EXPECT_EQ(analyzed.load(), 0);

    manager.submitCapture(tagged(22), 0, 0, 22, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    auto page = manager.popResult();
    EXPECT_EQ(lanes.engine->lastSide.load(), 960);
    EXPECT_EQ(page.maxSide, 960);
    EXPECT_EQ(analyzed.load(), 1);
}

TEST(OcrManagerLanes, ASupersededCaptureIsNotAnalyzedOrPublished)
{
    std::atomic<int> analyzed{0};
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.setResultPostProcessor([&](OCREngineResult &) { ++analyzed; });
    lanes.engine->hold(21);
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(21));
    manager.submitCapture(tagged(22), 0, 0, 22, 8);
    lanes.engine->release();
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    const auto page = manager.popResult();
    EXPECT_EQ(page.result.items.front().text, "t22");
    EXPECT_EQ(analyzed.load(), 1);
}

TEST(OcrManagerLanes, CancelStopsTheRunAndDoesNotPublishOrNotify)
{
    std::atomic<int> analyzed{0}, completed{0};
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.setResultPostProcessor([&](OCREngineResult &) { ++analyzed; });
    manager.setCompletionCallback([&] { ++completed; });
    lanes.engine->cooperative.store(true);
    lanes.engine->hold(21);
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    ASSERT_TRUE(lanes.engine->waitForCall(21));
    manager.cancel();
    ASSERT_TRUE(waitUntil([&] { return !manager.isProcessing(); }));
    EXPECT_EQ(lanes.engine->cancellations.load(), 1);
    EXPECT_EQ(analyzed.load(), 0);
    EXPECT_EQ(completed.load(), 0);
    EXPECT_FALSE(manager.hasResult());

    manager.submitCapture(tagged(22), 0, 0, 22, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_EQ(manager.popResult().result.items.front().text, "t22");
}

TEST(OcrManagerLanes, CancellationDuringDisplayAnalysisCannotPublishTheResult)
{
    std::promise<void> entered, release;
    auto enteredFuture = entered.get_future();
    auto released = release.get_future();
    std::atomic<int> completed{0};
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.setCompletionCallback([&] { ++completed; });
    manager.setResultPostProcessor(
        [&](OCREngineResult &)
        {
            entered.set_value();
            released.wait();
        });
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    const auto reached = enteredFuture.wait_for(3s);
    if (reached != std::future_status::ready)
    {
        release.set_value();
    }
    ASSERT_EQ(reached, std::future_status::ready);
    manager.cancel();
    release.set_value();
    ASSERT_TRUE(waitUntil([&] { return !manager.isProcessing(); }));
    EXPECT_FALSE(manager.hasResult());
    EXPECT_EQ(completed.load(), 0);
}

TEST(OcrManagerLanes, DeadlineStopsTheRunAndCompletesWithAnEmptyResult)
{
    Lanes lanes(50);
    auto &manager = OCRManager::get();
    lanes.engine->cooperative.store(true);
    lanes.engine->hold(21);
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_TRUE(manager.popResult().result.items.empty());
    EXPECT_EQ(lanes.engine->cancellations.load(), 1);
    manager.submitCapture(tagged(22), 0, 0, 22, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_EQ(manager.popResult().result.items.front().text, "t22");
}

TEST(OcrManagerLanes, ASlowProviderCannotAccumulateConcurrentInferences)
{
    Lanes lanes(50);
    auto &manager = OCRManager::get();
    lanes.engine->hold(21); // deliberately ignores its stop request
    manager.submitCapture(tagged(21), 0, 0, 21, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    manager.popResult();
    manager.submitCapture(tagged(22), 0, 0, 22, 8);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_TRUE(manager.popResult().result.items.empty());
    EXPECT_EQ(lanes.engine->calls(), (std::vector<int32_t>{21}));
    lanes.engine->release();
}

TEST(OcrManagerLanes, ContinuousWatchFramesDoNotCancelTheReadInProgress)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    lanes.engine->cooperative.store(true);
    lanes.engine->hold(21);
    manager.submitCapture(tagged(21), 0, 0, 21, 8, OCRManager::Purpose::Watch, 480);
    ASSERT_TRUE(lanes.engine->waitForCall(21));
    manager.submitCapture(tagged(22), 0, 0, 22, 8, OCRManager::Purpose::Watch, 480);
    EXPECT_EQ(lanes.engine->cancellations.load(), 0);
    lanes.engine->release();
    ASSERT_TRUE(lanes.engine->waitForCall(22));
    ASSERT_TRUE(waitUntil([&] { return !manager.isProcessing(); }));
    EXPECT_EQ(lanes.engine->cancellations.load(), 0);
}

TEST(OcrManagerLanes, WatchPopupsStillReceiveDisplayAnalysis)
{
    std::atomic<int> analyzed{0};
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.setResultPostProcessor([&](OCREngineResult &) { ++analyzed; });
    manager.submitCapture(tagged(21), 0, 0, 21, 8, OCRManager::Purpose::WatchPopups, 480);
    ASSERT_TRUE(waitUntil([&] { return manager.hasResult(); }));
    EXPECT_EQ(analyzed.load(), 1);
}

TEST(OcrManagerLanes, ABackgroundResultComesBackWithItsId)
{
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.submitBackground(7, tagged(31), 0, 0, 31, 8);
    manager.submitBackground(9, tagged(32), 0, 0, 32, 8);
    ASSERT_TRUE(waitUntil([&] { return lanes.done.load() == 2; }));
    std::lock_guard<std::mutex> lock(lanes.mutex);
    EXPECT_EQ(lanes.ids, (std::vector<uint64_t>{7, 9}));
    EXPECT_FALSE(manager.hasResult()); // the foreground slot saw nothing
}

TEST(OcrManagerLanes, ABackgroundReadIsQuietAndACaptureIsNot)
{
    // Spec 067 FR-017: the engine is told not to log what a background read
    // finds, even at debug level; a capture's text is logged as it always was.
    Lanes lanes;
    auto &manager = OCRManager::get();
    manager.submitBackground(1, tagged(33), 0, 0, 33, 8);
    manager.submitCapture(tagged(43), 0, 0, 43, 8);
    ASSERT_TRUE(
        waitUntil([&] { return lanes.engine->wasQuiet(33).has_value() && lanes.engine->wasQuiet(43).has_value(); }));
    EXPECT_EQ(lanes.engine->wasQuiet(33), std::optional<bool>(true));
    EXPECT_EQ(lanes.engine->wasQuiet(43), std::optional<bool>(false));
}