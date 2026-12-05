/// @file session.cc
/// @brief Spec 067 T016: the stream loop and the recogniser's background lane.

#include "screen_text/session.hh"

#include "screen_text/lens.hh"

#include "kaiwa/platform/display.hh"
#include "ocr_popups.hh"
#include "kaiwa/platform/screen_stream.hh"
#include "ocr/ocr_engine.hh"
#include "ocr/ocr_log.hh"
#include "screen_text/reader.hh"
#include "settings/manager.hh"
#include "capture_toast.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"

#include <algorithm>
#include <chrono>
#include <limits>

namespace Kaiwa::ScreenText
{

namespace
{
using Clock = SessionCore::Clock;
using namespace std::chrono_literals;

int64_t nowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

constexpr int32_t kDefaultIntervalMs = 100; ///< ocr.screen_text.interval_ms [H]
constexpr int64_t kLensToggleMs = 10000;    ///< a lens shown by its shortcut hides by itself after this [H] (R3)
constexpr auto kMinuteLog = 60s;
/// How long a lookup waits for the read of the text under it before it is given up.
constexpr auto kLookupWait = 3s;

/// A lookup landed on text not read yet and waits for its read: say so by
/// the pointer, as a capture says so while it reads (FR-010). On the UI
/// thread, where the toast lives.
void sayReading(Point p)
{
    KaiwaUI::Tasks::post(
        [p]
        {
            ::CaptureToast::show(KaiwaUI::Text::tr("capture.status.recognizing"), /*error=*/false, p.x + 16, p.y + 16);
        });
}

/// The wait is over: the card opened, the wait was given up, or the mode
/// stopped. Takes back only its own words.
void stopSayingReading()
{
    KaiwaUI::Tasks::post([] { ::CaptureToast::hideIf(KaiwaUI::Text::tr("capture.status.recognizing")); });
}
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

namespace
{
/// Lines as a recogniser's result for a capture of @p area: polygons from its corner.
Kaiwa::OCR::OCREngineResult resultFrom(const std::vector<const CacheLine *> &lines, const Rect &area)
{
    Kaiwa::OCR::OCREngineResult result;
    for (const CacheLine *line : lines)
    {
        Kaiwa::OCR::OCRTextResult item;
        item.text = line->text;
        item.display_text = line->displayText;
        item.constructions = line->constructions;
        item.confidence = line->confidence;
        item.vertical = line->vertical;
        item.glyph_size = line->glyphSize;
        item.spans = line->spans;
        for (const Point &p : line->polygon)
        {
            item.polygon.push_back({static_cast<float>(p.x - area.x), static_cast<float>(p.y - area.y)});
        }
        result.items.push_back(std::move(item));
    }
    return result;
}
} // namespace

std::optional<Kaiwa::OCR::OCREngineResult> Session::answerCapture(const Rect &area)
{
    if (state() != SessionState::Reading)
    {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_core.canAnswer(area))
    {
        return std::nullopt;
    }
    Kaiwa::OCR::OCREngineResult result = resultFrom(m_core.cache().linesIn(area), area);
    LOG_INFO("[screen text] capture answered from what is known: {} line(s)\n", result.items.size());
    return result;
}

std::optional<Kaiwa::OCR::OCREngineResult> Session::followCapture(const Rect &area)
{
    if (state() != SessionState::Reading)
    {
        return std::nullopt;
    }
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_core.watchBand() && intersects(*m_core.watchBand(), area))
    {
        return std::nullopt; // Watch's band: its own boxes follow it
    }
    // Current lines only: one the screen changed under is left out until it is read again.
    return resultFrom(m_core.cache().linesIn(area), area);
}

Session::Hover Session::hovered() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_hover;
}

void Session::toggleLens()
{
    if (state() != SessionState::Reading)
    {
        return;
    }
    const bool shown = nowMs() < m_lensToggledUntilMs.load(std::memory_order_acquire);
    m_lensToggledUntilMs.store(shown ? 0 : nowMs() + kLensToggleMs, std::memory_order_release);
    LOG_INFO("[lens] shortcut: {}\n", shown ? "hidden" : "shown");
}

Session::HoverCard Session::lastHoverCard() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_hoverCard;
}

uint64_t Session::generation() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return m_core.cache().generation();
}

std::vector<CacheLine> Session::currentLines() const
{
    std::lock_guard<std::mutex> lock(m_mutex);
    std::vector<CacheLine> out;
    for (const CacheLine &line : m_core.cache().all())
    {
        if (line.state == LineState::Current)
        {
            out.push_back(line);
        }
    }
    return out;
}

void Session::setPainted(const std::vector<Rect> &areas)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_core.setPainted(areas);
}

void Session::setWatchBand(std::optional<Rect> band, std::vector<CacheLine> lines)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_core.setWatchBand(band, std::move(lines));
}

void Session::setMasked(const std::vector<Rect> &areas)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_own = areas;
    m_core.setMasked(areas);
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
    if (!Reader::ready())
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
    Reader::setResultCallback([this](uint64_t id, Kaiwa::OCR::OCREngineResult &&result)
                              { onBackgroundResult(id, std::move(result)); });

    m_locked.store(false);
    m_state.store(SessionState::Starting, std::memory_order_release);
    m_running.store(true);
    m_thread = std::thread(&Session::loop, this);
    m_pollThread = std::thread(&Session::pollLoop, this);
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
    if (m_pollThread.joinable())
    {
        m_pollThread.join();
    }
    Reader::setResultCallback(nullptr);
    Platform::ScreenStream::stop();
    {
        // Everything the screen showed is forgotten (FR-014).
        std::lock_guard<std::mutex> lock(m_mutex);
        m_core = SessionCore();
        m_inflight.reset();
        m_pending.reset();
    }
    stopSayingReading();
    m_lensHeld.store(false, std::memory_order_release);
    m_lensToggledUntilMs.store(0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_hover = {};
    }
    m_state.store(SessionState::Off, std::memory_order_release);
    m_notShared.store(false, std::memory_order_release);
#ifdef KAIWA_UI_TESTS
    m_testScreen.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        m_testShared.clear();
    }
#endif
    LOG_INFO("[screen text] off, everything forgotten\n");
}

void Session::onLock(bool locked)
{
    if (!on())
    {
        return;
    }
    m_locked.store(locked, std::memory_order_release);
    if (locked)
    {
        // At once, not a loop later: the badge goes with the lock (FR-015),
        // and the held key reads nothing meanwhile. The loop stops the stream.
        m_state.store(SessionState::Paused, std::memory_order_release);
    }
    else
    {
        m_resume.store(true, std::memory_order_release);
#ifdef KAIWA_UI_TESTS
        if (m_testScreen.load(std::memory_order_acquire))
        {
            m_state.store(SessionState::Reading, std::memory_order_release); // no stream to bring it back
        }
#endif
    }
    LOG_INFO("[screen text] {}\n", locked ? "paused: the session is locked" : "resuming: reading everything again");
}

void Session::loop()
{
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
                if (frame->pointer)
                {
                    // Where nothing else says it (Wayland): the stream does.
                    pointer = Point{frame->pointer->x, frame->pointer->y};
                    m_streamPointer = pointer;
                }
                // A selection overlay is up (or just went): its pixels are not
                // the page, and the page has not changed.
                if (nowMs() >= m_holdUntilMs.load(std::memory_order_acquire))
                {
                    m_core.onFrame(std::move(*frame), now);
                }
                m_state.store(SessionState::Reading, std::memory_order_release);
            }
            else
            {
                m_core.tick(now); // a paused picture, a caption holding still
            }

            // One read at a time: the next is chosen when the last is back, so
            // the one nearest the pointer goes first (FR-005).
            if (m_inflight && now - m_inflight->since > std::chrono::milliseconds(Reader::timeoutMs() + 1000))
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
                    m_inflight = flight;
                    Reader::submit(read->jobId, read->crop);
                }
            }

            if (now - lastLog >= kMinuteLog)
            {
                const auto c = m_core.takeCounters();
                LOG_INFO("[screen text] last minute: {} frame(s), {} tile(s) changed, {} read(s), {} dropped, {:.0f} "
                         "ms reading\n",
                         c.frames, c.tilesChanged, c.jobsRead, c.jobsDropped, c.readMs);
                lastLog = now;
            }
        }
    }
}

namespace
{
/// A modifier by its name in Settings.
Platform::Display::Modifier modifierNamed(const std::string &name)
{
    if (name == "Shift")
    {
        return Platform::Display::Modifier::Shift;
    }
    if (name == "Ctrl")
    {
        return Platform::Display::Modifier::Ctrl;
    }
    if (name == "Alt")
    {
        return Platform::Display::Modifier::Alt;
    }
    if (name == "Super" || name == "Cmd")
    {
        return Platform::Display::Modifier::Super;
    }
    return Platform::Display::Modifier::Shift;
}

/// The modifier the learner chose for looking a word up (Settings, spec 067).
Platform::Display::Modifier lookupModifier()
{
    return modifierNamed(Settings::SettingsManager::get().getString("hotkeys.screen_text_lookup", "Shift"));
}

/// The modifier held for Lens Mode (spec 068, D4): Alt by default. Never the
/// lookup key: Settings refuses it, and if the file says so anyway, the lens
/// has no key rather than two meanings for one.
std::optional<Platform::Display::Modifier> lensModifier()
{
    const auto lens = modifierNamed(Settings::SettingsManager::get().getString("hotkeys.screen_text_lens", "Alt"));
    if (lens == lookupModifier())
    {
        return std::nullopt;
    }
    return lens;
}

/// How long the pointer rests on a word, with no key, before its card opens
/// (spec 068 D3, research R4). 0 turns hovering alone off.
std::chrono::milliseconds hoverRest()
{
    const int32_t ms = Settings::SettingsManager::get().getInt("ocr.screen_text.hover_ms",
                                                               static_cast<int32_t>(LookupGesture::kHoverRest.count()));
    return std::chrono::milliseconds(std::max(0, ms));
}

/// The code point index of byte @p offset in @p text.
std::size_t codePointAt(const std::string &text, uint32_t offset)
{
    std::size_t n = 0;
    for (std::size_t i = 0; i < text.size() && i < offset; ++i)
    {
        n += (static_cast<unsigned char>(text[i]) & 0xC0) != 0x80 ? 1 : 0;
    }
    return n;
}

/// What a lookup needs of the line under the pointer, copied out of the cache.
struct Spot
{
    LookupGesture::Target target;
    std::string fromPoint;
    std::string line;
};

std::optional<Spot> spotAt(const SessionCore &core, Point p)
{
    const CacheLine *line = core.answerLineAt(p); // Watch's own lines inside its band (FR-021)
    if (line == nullptr)
    {
        return std::nullopt;
    }
    const auto offset = byteOffsetAt(*line, p);
    if (!offset.has_value())
    {
        return std::nullopt;
    }
    // The lookup starts at the word the lens marks there, when the line has
    // been described: resting on 強 of 勉強 asks for 勉強 (spec 068 US3).
    uint32_t from = *offset;
    std::size_t cp = 0;
    for (std::size_t i = 0; i < line->text.size() && i < *offset; ++i)
    {
        cp += (static_cast<unsigned char>(line->text[i]) & 0xC0) != 0x80 ? 1 : 0;
    }
    if (const auto begin = Lens::wordStart(line->id, line->text, cp))
    {
        std::size_t seen = 0;
        for (std::size_t i = 0; i < line->text.size(); ++i)
        {
            if ((static_cast<unsigned char>(line->text[i]) & 0xC0) != 0x80)
            {
                if (seen == *begin)
                {
                    from = static_cast<uint32_t>(i);
                    break;
                }
                ++seen;
            }
        }
    }
    return Spot{{line->id, *offset}, line->text.substr(from), line->text};
}
} // namespace

void Session::holdFrames(bool hold)
{
    if (hold)
    {
        m_holdUntilMs.store(std::numeric_limits<int64_t>::max(), std::memory_order_release);
    }
    else if (m_holdUntilMs.load(std::memory_order_acquire) == std::numeric_limits<int64_t>::max())
    {
        // The overlay is gone but the compositor is still repainting what was
        // under it: a moment before the frames count again.
        m_holdUntilMs.store(nowMs() + 600, std::memory_order_release);
    }
}

bool Session::lookupAtPointer()
{
    LOG_INFO("[screen text] lookup shortcut pressed (mode {})\n",
             state() == SessionState::Reading ? "reading" : "not reading");
    if (state() != SessionState::Reading)
    {
        return true; // nothing to look up in, and nothing to ask the learner
    }
    Point p;
    if (const auto at = Platform::Display::pointer())
    {
        p = Point{at->first, at->second};
    }
    else
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_streamPointer)
        {
            LOG_INFO("[screen text] lookup shortcut: no pointer is known, the learner clicks the word\n");
            return false;
        }
        p = *m_streamPointer;
    }
    lookupAt(p);
    return true;
}

void Session::lookupAt(Point p)
{
    if (state() != SessionState::Reading)
    {
        return;
    }
    const auto now = Clock::now();
    std::optional<Spot> spot;
    bool inBand = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        spot = spotAt(m_core, p);
        inBand = !spot.has_value() && m_core.inWatchBand(p);
        LOG_INFO("[screen text] lookup at a point: {}\n", spot.has_value() ? "a line is there"
                                                          : inBand         ? "in Watch's band, where Watch has no line"
                                                                           : "no current line, reading around it");
        if (!spot.has_value() && !inBand)
        {
            // Stale or unread: read around the point, and answer when it lands.
            m_core.lookupAt(p, now);
            m_pending = Pending{p, now};
        }
    }
    if (!spot.has_value() && !inBand)
    {
        sayReading(p);
    }
    if (spot.has_value())
    {
        KaiwaUI::Popups::lookupFromScreenText(std::move(spot->fromPoint), std::move(spot->line));
    }
}

std::optional<std::pair<int32_t, int32_t>> Session::pointerNow()
{
#ifdef KAIWA_UI_TESTS
    if (m_testScreen.load(std::memory_order_acquire))
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (!m_testPointer)
        {
            return std::nullopt;
        }
        return std::pair<int32_t, int32_t>{m_testPointer->x, m_testPointer->y};
    }
#endif
    return Platform::Display::pointer();
}

std::optional<bool> Session::keyHeld(Platform::Display::Modifier m, bool isLookupKey)
{
#ifdef KAIWA_UI_TESTS
    if (m_testScreen.load(std::memory_order_acquire))
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return isLookupKey && m_testHeld; // the lens key is never down in a test
    }
#endif
    (void)isLookupKey;
    return Platform::Display::modifierHeld(m);
}

#ifdef KAIWA_UI_TESTS
void Session::startForTests(const Rect &monitor, std::vector<CacheLine> lines)
{
    stop();
    const auto now = Clock::now();
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        // A blank monitor's first frame, every read of it finished empty,
        // then the test's lines: all of the monitor known, as after a while
        // reading a still page.
        m_core = SessionCore(0ms);
        Platform::ScreenStream::Frame frame;
        frame.image.width = monitor.width;
        frame.image.height = monitor.height;
        frame.image.stride = monitor.width * 4;
        frame.image.originX = monitor.x;
        frame.image.originY = monitor.y;
        frame.image.pixels.assign(
            static_cast<std::size_t>(frame.image.stride) * static_cast<std::size_t>(monitor.height), 0);
        frame.sequence = 1;
        m_core.onFrame(std::move(frame), now);
        while (auto read = m_core.nextRead({monitor.x, monitor.y}, now))
        {
            m_core.onResult(read->jobId, {}, {}, now);
        }
        m_core.cache().add(std::move(lines));
        m_testPointer.reset();
        m_testHeld = false;
        m_pending.reset();
    }
    m_testScreen.store(true, std::memory_order_release);
    m_running.store(true, std::memory_order_release);
    m_state.store(SessionState::Reading, std::memory_order_release);
    m_pollThread = std::thread(&Session::pollLoop, this);
}

void Session::setTestShared(std::vector<Rect> shared)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_testShared = std::move(shared);
}

void Session::setTestInput(std::optional<Point> pointer, bool lookupKeyHeld)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    m_testPointer = pointer;
    m_testHeld = lookupKeyHeld;
}
#endif

void Session::pollLoop()
{
    LookupGesture gesture;
    std::optional<Point> restingAt; // where the pointer sits while the key is held over unread text
    auto restingSince = Clock::now();
    bool asked = false;

    bool lensWasHeld = false;
    int32_t settingsTick = 0;
    Platform::Display::Modifier modifier = lookupModifier();
    std::optional<Platform::Display::Modifier> lensKey = lensModifier();
    std::chrono::milliseconds hover = hoverRest();
    while (m_running.load(std::memory_order_acquire))
    {
        std::this_thread::sleep_for(33ms);
        giveUpStaleLookup(Clock::now());
        if (++settingsTick >= 15) // twice a second: Settings may have changed a key
        {
            settingsTick = 0;
            // Where the pointer is, against what the stream may follow: on a
            // monitor the learner did not share, the badge says so there.
            std::vector<Rect> shared;
#ifdef KAIWA_UI_TESTS
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                shared = m_testShared;
            }
            if (shared.empty() && !m_testScreen.load(std::memory_order_acquire))
#endif
            {
                for (const auto &r : Platform::ScreenStream::followableMonitors())
                {
                    shared.push_back(r);
                }
            }
            std::optional<Point> where;
            if (const auto at = pointerNow())
            {
                where = Point{at->first, at->second};
            }
            else
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                where = m_streamPointer;
            }
            m_notShared.store(state() == SessionState::Reading && SessionCore::offSharedMonitors(where, shared),
                              std::memory_order_release);
            modifier = lookupModifier();
            lensKey = lensModifier();
            hover = hoverRest();
        }
        if (state() != SessionState::Reading)
        {
            gesture.update(false, std::nullopt, Clock::now());
            m_lensHeld.store(false, std::memory_order_release);
            lensWasHeld = false;
            continue;
        }

        // Lens Mode (spec 068): the lens shows while its key is held. On the
        // press, the foreground application is told the key was part of a
        // combination, so its release opens no menu (research R3).
        const bool lensHeld = (lensKey && keyHeld(*lensKey, /*isLookupKey=*/false).value_or(false)) ||
                              nowMs() < m_lensToggledUntilMs.load(std::memory_order_acquire);
        // The lens also shows by its shortcut, with no lens key when that key
        // is the lookup key: then there is no release to mask.
        if (lensHeld && !lensWasHeld && lensKey)
        {
            Platform::Display::maskModifierRelease(*lensKey);
        }
        lensWasHeld = lensHeld;
        m_lensHeld.store(lensHeld, std::memory_order_release);

        // Where the system cannot say whether the key is held, nothing looks
        // anything up from the keyboard (Wayland has its own gesture, US4).
        const bool held = keyHeld(modifier, /*isLookupKey=*/true).value_or(false);
        const auto at = pointerNow();
        if (!at)
        {
            gesture.update(false, std::nullopt, Clock::now());
            restingAt.reset();
            asked = false;
            continue;
        }
        const Point p{at->first, at->second};
        const auto now = Clock::now();

        std::optional<Spot> spot;
        bool overOwn = false;
        bool rereading = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            spot = spotAt(m_core, p);
            rereading = !spot && m_core.cache().staleAt(p);
            m_hover = spot ? Hover{spot->target.lineId, codePointAt(spot->line, spot->target.byteOffset)} : Hover{};
            overOwn = std::any_of(m_own.begin(), m_own.end(), [&](const Rect &r) { return contains(r, p); });
        }
        if (!held)
        {
            // No key: resting on a word opens its card after the hover rest
            // (spec 068 D3), on text already read only; nothing is read for
            // a pointer that merely passes.
            restingAt.reset();
            asked = false;
            if (rereading && !overOwn)
            {
                // The line under the pointer is being read again: the rest
                // goes on, and the card opens once the line is back with its
                // id (TextCache::replace) if the pointer stayed.
                continue;
            }
            if (overOwn)
            {
                // Over the card this rest opened: still the same rest. Reset
                // here, it fired again the moment the card was closed with
                // Escape under a pointer that never moved (decision log 026).
                continue;
            }
            const bool armed = hover.count() > 0 && spot.has_value();
            if (gesture.update(armed, spot ? std::optional{spot->target} : std::nullopt, now, hover))
            {
                LOG_INFO("[screen text] card opened by hovering (rest {} ms)\n", hover.count());
                {
                    std::lock_guard<std::mutex> lock(m_mutex);
                    if (const CacheLine *line = m_core.answerLineAt(p))
                    {
                        m_hoverCard = HoverCard{m_hoverCard.serial + 1, line->bounds};
                    }
                }
                KaiwaUI::Popups::lookupFromScreenText(std::move(spot->fromPoint), std::move(spot->line),
                                                      /*withoutFocus=*/true);
            }
            continue;
        }
        if (spot.has_value())
        {
            restingAt.reset();
            asked = false;
            if (gesture.update(true, spot->target, now))
            {
                KaiwaUI::Popups::lookupFromScreenText(std::move(spot->fromPoint), std::move(spot->line));
            }
            continue;
        }

        // Over text that is stale or not read yet: read around the pointer
        // first, and open the card when that read lands (FR-010). Not in
        // Watch's band, which Watch reads (FR-021).
        gesture.update(true, std::nullopt, now);
        bool inBand = false;
        {
            std::lock_guard<std::mutex> lock(m_mutex);
            inBand = m_core.inWatchBand(p);
        }
        if (inBand)
        {
            restingAt.reset();
            asked = false;
            continue;
        }
        if (!restingAt || restingAt->x != p.x || restingAt->y != p.y)
        {
            restingAt = p;
            restingSince = now;
            asked = false;
        }
        else if (!asked && now - restingSince >= LookupGesture::kRest)
        {
            asked = true;
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_core.lookupAt(p, now);
                m_pending = Pending{p, now};
            }
            sayReading(p);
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
    stats.detOnGpu = result.det_on_gpu;
    stats.recOnGpu = result.rec_on_gpu;
    auto lines = SessionCore::linesFrom(result.items, flight.originX, flight.originY, flight.scale, now,
                                        Settings::SettingsManager::get().getBool("ocr.hide_printed_furigana", true));
    m_core.onResult(id, std::move(lines), stats, now);

    // A lookup waited for this read: answer it now the line is there.
    if (m_pending && now - m_pending->since > kLookupWait)
    {
        m_pending.reset();
        stopSayingReading();
    }
    if (m_pending)
    {
        if (auto spot = spotAt(m_core, m_pending->point))
        {
            stopSayingReading();
            KaiwaUI::Popups::lookupFromScreenText(std::move(spot->fromPoint), std::move(spot->line));
            m_pending.reset();
        }
    }
}

void Session::giveUpStaleLookup(SessionCore::Clock::time_point now)
{
    bool gaveUp = false;
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (m_pending && now - m_pending->since > kLookupWait)
        {
            m_pending.reset();
            gaveUp = true;
        }
    }
    if (gaveUp)
    {
        // No read landed in time (nothing there to read, or reading stopped):
        // the toast does not stay up for a card that will not come.
        LOG_INFO("[screen text] lookup given up: no read landed within {} s\n",
                 std::chrono::duration_cast<std::chrono::seconds>(kLookupWait).count());
        stopSayingReading();
    }
}

} // namespace Kaiwa::ScreenText
