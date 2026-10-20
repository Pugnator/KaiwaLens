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
#include <mutex>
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

    Lanes()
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
        manager.startWithEngine(engine, 5000);
        // The warm-up read is the first thing the worker does.
        waitUntil([this] { return engine->waitForCall(320, 10ms); });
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
    const auto region = manager.lastCaptureRegion();
    EXPECT_EQ(region.x, 5);
    EXPECT_EQ(region.w, 22);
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
