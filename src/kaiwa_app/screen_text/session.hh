/// @file session.hh
/// @brief The screen text cache as a mode the learner turns on (spec 067
/// T016, data-model CacheSession): the stream loop, the recogniser's
/// background lane, and what happens on lock and on stop.
///
/// Off means nothing runs: no stream, no thread, no memory held (FR-012,
/// FR-014). The mode is started only by the learner (D2).
#pragma once

#include "kaiwa/platform/display.hh"
#include "screen_text/lookup_gesture.hh"
#include "screen_text/session_core.hh"

#include <atomic>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace Kaiwa::OCR
{
struct OCREngineResult;
}

namespace Kaiwa::ScreenText
{

enum class SessionState : uint8_t
{
    Off,
    Starting, ///< permission asked, stream opening, no frame yet
    Reading,
    Paused, ///< the session is locked (FR-015)
};

class Session
{
  public:
    static Session &get();

    /// Starts reading the monitor under the pointer. False, with why(), when
    /// the recogniser is not ready or the system refuses the screen (FR-018);
    /// the mode then stays off.
    bool start();

    /// Stops, and forgets everything: lines, jobs, the stream's buffers.
    void stop();

    bool toggle();

    SessionState state() const
    {
        return m_state.load(std::memory_order_acquire);
    }
    bool on() const
    {
        return state() != SessionState::Off;
    }

    /// In the learner's words; empty when nothing went wrong.
    std::string why() const;

    /// The session was locked or unlocked (events.hh). A locked session reads
    /// nothing; unlocking reads everything again.
    void onLock(bool locked);

    /// Runs @p fn on the core with the lock held: the one way the rest of the
    /// application reads the cache (lookups, capture from the cache).
    template <typename Fn> auto withCore(Fn &&fn)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        return fn(m_core);
    }

    /// A capture of @p area, answered from the cache when every part of it
    /// is known (spec 067 D3): the lines as a recogniser result, polygons
    /// relative to @p area's corner as a capture's are. Nothing when the mode
    /// is off or any part is stale or unread.
    std::optional<Kaiwa::OCR::OCREngineResult> answerCapture(const Rect &area);

    /// What an open capture of @p area should show now (FR-022): its lines
    /// the cache holds current, as answerCapture() gives them, leaving out
    /// any the screen changed under until they are read again. Nothing when
    /// the mode is off or the area touches Watch's band.
    std::optional<Kaiwa::OCR::OCREngineResult> followCapture(const Rect &area);

    /// KaiwaLens's own windows, which are never read (R6): their tiles are
    /// left out of the comparison.
    void setMasked(const std::vector<Rect> &areas);

    /// Watch's band and the lines it last accepted there, in desktop units,
    /// each time either changes; nullopt once Watch stops (FR-021). The band
    /// is not read, and a lookup inside it answers from these lines.
    void setWatchBand(std::optional<Rect> band, std::vector<CacheLine> lines);

    /// Lens Mode's marks, on systems whose screen stream shows its window:
    /// their pixels are not a change of the page (spec 068 R2).
    void setPainted(const std::vector<Rect> &areas);

    /// The monitor being read, in desktop units; empty before the first frame.
    Rect monitor() const;

    /// One lookup at the pointer, as the held key makes: for the desktops
    /// that cannot say whether a key is held, where a shortcut asks for it
    /// instead (spec 067 D6). The pointer is the system's, else the one the
    /// stream last reported.
    /// False when no pointer is known to ask about (the compositor does not
    /// say where it is): the caller then lets the learner click the word and
    /// calls lookupAt() with the click.
    bool lookupAtPointer();

    /// The cache holds still while a selection overlay of KaiwaLens covers the
    /// screen: frames are dropped, so the overlay (dimmed pixels) is never
    /// read as the page, and nothing is read again when it goes. Released with
    /// false, after a short settle.
    void holdFrames(bool hold);

    /// One lookup at @p p, in desktop units: the card from the cache, or a
    /// read around it first.
    void lookupAt(Point p);

    /// The pointer is on a monitor the learner did not share (Wayland): the
    /// badge says so there (contracts/interface.md). Checked twice a second.
    bool notShared() const
    {
        return m_notShared.load(std::memory_order_acquire);
    }

    /// Lens Mode (spec 068): the lens key is held now, while the mode reads.
    bool lensHeld() const
    {
        return m_lensHeld.load(std::memory_order_acquire);
    }

    /// Where the desktop cannot say whether a key is held (Wayland), a
    /// shortcut shows the lens and a second press hides it; it also hides by
    /// itself a while after the press, so a forgotten lens does not stay up
    /// (spec 068 R3).
    void toggleLens();

    /// The word under the pointer, for the lens's grammar layer: its line and
    /// its character (code points). lineId 0: the pointer is over no line.
    struct Hover
    {
        uint64_t lineId = 0;
        std::size_t cp = 0;
    };
    Hover hovered() const;

    /// The last card opened by hovering alone (spec 068 US3 scenario 5): a
    /// serial that changes with each one, and the line it was opened on, so
    /// the card can close when the pointer leaves both. serial 0: none yet.
    struct HoverCard
    {
        uint64_t serial = 0;
        Rect line;
    };
    HoverCard lastHoverCard() const;

    /// Changes whenever the cache's lines change (TextCache::generation).
    uint64_t generation() const;

    /// A copy of the cache's current lines: the lens lays out from it on the
    /// main thread without holding the cache.
    std::vector<CacheLine> currentLines() const;

#ifdef KAIWA_UI_TESTS
    /// The interface tests' screen (spec 067 T064): the mode reading
    /// @p monitor as if all of it had been read and held @p lines, with no
    /// stream, no recogniser and no permission. The held-key loop runs on
    /// setTestInput() instead of the system's pointer and keyboard, so a
    /// test cannot be steered by the desk it runs at. stop() ends it.
    void startForTests(const Rect &monitor, std::vector<CacheLine> lines);

    /// What the held-key loop sees while startForTests() runs: the pointer
    /// (nothing: the system says no pointer) and whether the lookup key is down.
    void setTestInput(std::optional<Point> pointer, bool lookupKeyHeld);

    /// The monitors the stream may follow, as the test says (on Wayland, the
    /// ones shared); empty: the system's.
    void setTestShared(std::vector<Rect> shared);
#endif

  private:
    /// The pointer and the lookup key as the held-key loop reads them: the
    /// system's, or the interface tests' (startForTests).
    std::optional<std::pair<int32_t, int32_t>> pointerNow();
    std::optional<bool> keyHeld(Platform::Display::Modifier m, bool isLookupKey);

    Session() = default;
    void loop();
    void pollLoop();
    void onBackgroundResult(uint64_t id, Kaiwa::OCR::OCREngineResult &&result);
    /// A lookup waiting for its read longer than kLookupWait is dropped,
    /// and its "Recognizing" taken back (FR-010).
    void giveUpStaleLookup(SessionCore::Clock::time_point now);

    struct Inflight
    {
        uint64_t id = 0;
        double originX = 0;
        double originY = 0;
        double scale = 1.0;
        SessionCore::Clock::time_point since{};
    };

    mutable std::mutex m_mutex;
    SessionCore m_core;
    std::optional<Inflight> m_inflight;

    /// A lookup that found stale or unread text and waits for its read.
    struct Pending
    {
        Point point;
        SessionCore::Clock::time_point since;
    };
    std::optional<Pending> m_pending;
    std::optional<Point> m_streamPointer; ///< where the stream last saw the pointer (Wayland)
    std::atomic<SessionState> m_state{SessionState::Off};
    std::atomic<bool> m_running{false};
    std::atomic<bool> m_locked{false};
    std::atomic<bool> m_resume{false};
    /// Frames are dropped until this time (steady clock, milliseconds);
    /// INT64_MAX while the overlay is up.
    std::atomic<int64_t> m_holdUntilMs{0};
    std::thread m_thread;
    std::thread m_pollThread; ///< the held key, about 30 times a second
    std::string m_why;
    std::atomic<bool> m_notShared{false};         ///< notShared()
    std::atomic<bool> m_lensHeld{false};          ///< spec 068: the lens key, polled with the lookup key
    std::atomic<int64_t> m_lensToggledUntilMs{0}; ///< Wayland: the lens shown by its shortcut until then
    Hover m_hover;                                ///< under m_mutex
    HoverCard m_hoverCard;                        ///< under m_mutex
    std::vector<Rect> m_own; ///< KaiwaLens's own windows (setMasked), under m_mutex: no hover over a card
#ifdef KAIWA_UI_TESTS
    std::atomic<bool> m_testScreen{false}; ///< startForTests() runs
    std::vector<Rect> m_testShared;        ///< under m_mutex
    std::optional<Point> m_testPointer;    ///< under m_mutex
    bool m_testHeld = false;               ///< under m_mutex
#endif
};

} // namespace Kaiwa::ScreenText
