/// @file session.cc
/// @brief Spec 067 T016: the stream loop and the recogniser's background lane.

#include "screen_text/session.hh"

#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/screen_stream.hh"
#include "ocr/image_utils.hh"
#include "ocr/ocr_engine.hh"
#include "ocr/ocr_log.hh"
#include "ocr/ocr_manager.hh"
#include "settings/manager.hh"

#include <algorithm>
#include <chrono>

namespace Kaiwa::ScreenText
{

namespace
{
using Clock = SessionCore::Clock;
using namespace std::chrono_literals;

constexpr int32_t kDefaultIntervalMs = 100; ///< ocr.screen_text.interval_ms [H]
constexpr auto kMinuteLog = 60s;
} // namespace

Session &Session::get()
{
    static Session instance;
    return instance;
}

std::string Session::why() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_why;
}

Rect Session::monitor() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_core.monitor();
}

bool Session::toggle()
{
    if (on())
    {
        stop();
        return false;
    }
    return start();
}

bool Session::start()
{
    if (on())
    {
        return true;
    }
    auto &ocr = Kaiwa::OCR::OCRManager::get();
    if (!ocr.isReady())
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_why = "Text recognition is not ready yet.";
        return false;
    }
    if (!Platform::ScreenStream::permitted())
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_why = "KaiwaLens may not read the screen.";
        return false;
    }

    const auto where = Platform::Display::pointer();
    const Platform::ScreenStream::Point at =
        where ? Platform::ScreenStream::Point{where->first, where->second} : Platform::ScreenStream::Point{0, 0};
    if (!Platform::ScreenStream::follow(at))
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_why = Platform::ScreenStream::lastError();
        LOG_WARN("[screen text] cannot start: {}\n", m_why);
        return false;
    }

    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_why.clear();
        const int32_t interval =
            Settings::SettingsManager::get().getInt("ocr.screen_text.interval_ms", kDefaultIntervalMs);
        m_core = SessionCore(std::chrono::milliseconds(std::max(10, interval)));
        m_inflight.reset();
    }
    ocr.setBackgroundCallback(
        [this](uint64_t id, Kaiwa::OCR::OCREngineResult &&result, const Kaiwa::OCR::OCRManager::CaptureRegion &)
        { onBackgroundResult(id, std::move(result)); });

    m_locked.store(false);
    m_state.store(SessionState::Starting, std::memory_order_release);
    m_running.store(true);
    m_thread = std::thread(&Session::loop, this);
    LOG_INFO("[screen text] on\n");
    return true;
}

void Session::stop()
{
    if (!on() && !m_thread.joinable())
    {
        return;
    }
    m_running.store(false);
    if (m_thread.joinable())
    {
        m_thread.join();
    }
    auto &ocr = Kaiwa::OCR::OCRManager::get();
    ocr.setBackgroundCallback(nullptr);
    Platform::ScreenStream::stop();
    {
        // Everything the screen showed is forgotten (FR-014).
        std::lock_guard<std::mutex> lock(m_mutex);
        m_core = SessionCore();
        m_inflight.reset();
    }
    m_state.store(SessionState::Off, std::memory_order_release);
    LOG_INFO("[screen text] off, everything forgotten\n");
}

void Session::onLock(bool locked)
{
    if (!on())
    {
        return;
    }
    m_locked.store(locked, std::memory_order_release);
    if (!locked)
    {
        m_resume.store(true, std::memory_order_release);
    }
    LOG_INFO("[screen text] {}\n", locked ? "paused: the session is locked" : "resuming: reading everything again");
}

void Session::loop()
{
    auto &ocr = Kaiwa::OCR::OCRManager::get();
    int32_t intervalMs = 0;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        intervalMs = static_cast<int32_t>(
            Settings::SettingsManager::get().getInt("ocr.screen_text.interval_ms", kDefaultIntervalMs));
    }
    intervalMs = std::max(10, intervalMs);

    uint64_t lastSequence = 0;
    Point pointer{0, 0};
    bool wasPaused = false;
    auto lastLog = Clock::now();
    auto lastFrameAt = Clock::now() - std::chrono::hours(1);

    while (m_running.load(std::memory_order_acquire))
    {
        // Locked: no stream, nothing read, and no pixels held (FR-015, G5).
        if (m_locked.load(std::memory_order_acquire))
        {
            if (!wasPaused)
            {
                Platform::ScreenStream::stop();
                m_state.store(SessionState::Paused, std::memory_order_release);
                wasPaused = true;
            }
            std::this_thread::sleep_for(100ms);
            continue;
        }

        // The pointer decides the monitor (D4). Where the system does not say
        // (Wayland), the stream's own pointer takes over in US4.
        if (const auto at = Platform::Display::pointer())
        {
            pointer = Point{at->first, at->second};
        }
        if (wasPaused)
        {
            wasPaused = false; // the stream was stopped for the lock: open it again
            lastSequence = 0;
        }
        if (!Platform::ScreenStream::follow(Platform::ScreenStream::Point{pointer.x, pointer.y}))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs));
            continue;
        }

        // At most one frame per interval (SC-003): the stream keeps adding
        // up what changed meanwhile, so nothing is lost by not asking yet.
        const auto sinceFrame = Clock::now() - lastFrameAt;
        if (sinceFrame < std::chrono::milliseconds(intervalMs))
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(intervalMs) - sinceFrame);
        }
        auto frame = Platform::ScreenStream::next(lastSequence, std::chrono::milliseconds(intervalMs));
        const auto now = Clock::now();
        if (frame.has_value())
        {
            lastFrameAt = now;
        }
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            if (m_resume.exchange(false, std::memory_order_acq_rel))
            {
                m_core.resume(now);
            }
            if (frame.has_value())
            {
                lastSequence = frame->sequence;
                m_core.onFrame(std::move(*frame), now);
                m_state.store(SessionState::Reading, std::memory_order_release);
            }

            // One read at a time: the next is chosen when the last is back, so
            // the one nearest the pointer goes first (FR-005).
            if (m_inflight && now - m_inflight->since > std::chrono::milliseconds(ocr.timeoutMs() + 1000))
            {
                m_inflight.reset(); // the engine never answered
            }
            if (!m_inflight)
            {
                if (auto read = m_core.nextRead(pointer, now))
                {
                    Inflight flight;
                    flight.id = read->jobId;
                    flight.originX = read->crop.originX;
                    flight.originY = read->crop.originY;
                    flight.scale = read->crop.scale;
                    flight.since = now;
                    auto image = Kaiwa::OCR::captureToImage(read->crop);
                    const double w = image.width;
                    const double h = image.height;
                    m_inflight = flight;
                    ocr.submitBackground(read->jobId, std::move(image), flight.originX, flight.originY, w, h);
                }
            }

            if (now - lastLog >= kMinuteLog)
            {
                const auto c = m_core.takeCounters();
                LOG_INFO("[screen text] last minute: {} frame(s), {} tile(s) changed, {} read(s), {} dropped, {:.0f} ms reading\n",
                         c.frames, c.tilesChanged, c.jobsRead, c.jobsDropped, c.readMs);
                lastLog = now;
            }
        }
    }
}

void Session::onBackgroundResult(uint64_t id, Kaiwa::OCR::OCREngineResult &&result)
{
    const auto now = Clock::now();
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_inflight || m_inflight->id != id)
    {
        return; // a read from before a stop or a restart
    }
    const Inflight flight = *m_inflight;
    m_inflight.reset();

    ReadStats stats;
    stats.readMs = result.elapsed_ms;
    // det_on_gpu / rec_on_gpu join the log with the Auto routing work, which
    // adds them to the engine's result and is not on this branch yet.
    auto lines = SessionCore::linesFrom(result.items, flight.originX, flight.originY, flight.scale, now);
    m_core.onResult(id, std::move(lines), stats, now);
}

} // namespace Kaiwa::ScreenText
