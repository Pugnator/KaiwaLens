/**
 * @file focus_tour.cc
 * @brief The focus tour's controller (spec 023). See the header.
 */

#include "focus_tour.hpp"

#include "focus_layer.hpp"
#include "logger/log.hpp"
#include "practice_page.hpp"
#include "settings/manager.hpp"
#include "tour_anchors.hpp"
#include "tour_layout.hpp"
#include "tour_script.hpp"
#include "ui_text.hpp"

#include <filesystem>
#include <format>
#include <fstream>
#include <atomic>
#include <mutex>
#include <optional>
#include <shellscalingapi.h>
#include <utility>
#include <vector>

namespace FocusTour
{

namespace
{
std::mutex g_eventMutex;
std::vector<std::pair<Tour::Event, std::string>> g_events;
bool g_noJapanese = false;

std::optional<Tour::Model> g_model;
Tour::ChapterStates g_saved;
bool g_autoStartChecked = false;
bool g_wasRunning = false;
KaiwaMode g_lastMode = KaiwaMode::Idle;
std::string g_lastStepId;
#ifdef KAIWA_UI_TESTS
std::atomic<int> g_testPress{0};
#endif

constexpr Tour::ChapterId kChapters[] = {Tour::ChapterId::Reading, Tour::ChapterId::Card, Tour::ChapterId::Watch,
                                         Tour::ChapterId::Everything};

Tour::ChapterStates loadStates()
{
    const auto &settings = Settings::SettingsManager::get();
    Tour::ChapterStates states;
    for (const auto chapter : kChapters)
    {
        states[chapter] =
            Tour::stateFromString(settings.getString(std::string("tour.") + Tour::chapterKey(chapter), "not_started"));
    }
    return states;
}

Tour::Model &model()
{
    if (!g_model)
    {
        g_saved = loadStates();
        g_model.emplace(Tour::script(), g_saved);
    }
    return *g_model;
}

/// Persist chapter states that changed. Written as they change, so a crash
/// mid-tour resumes where it happened (FR-015).
void persist()
{
    if (!g_model)
    {
        return;
    }
    auto &settings = Settings::SettingsManager::get();
    bool changed = false;
    for (const auto &[chapter, state] : g_model->states())
    {
        if (g_saved[chapter] != state)
        {
            settings.setString(std::string("tour.") + Tour::chapterKey(chapter), Tour::stateToString(state));
            g_saved[chapter] = state;
            changed = true;
        }
    }
    if (changed)
    {
        settings.save();
    }
}

/// Append what happened at each step to `tour_record.txt` beside the user
/// database (FR-023, research R10). Local only; nothing is sent anywhere.
void flushRecords()
{
    if (!g_model)
    {
        return;
    }
    const auto records = g_model->takeRecords();
    if (records.empty())
    {
        return;
    }
    const auto path = std::filesystem::path(Settings::getUserDatabasePath()).parent_path() / "tour_record.txt";
    std::ofstream out(path, std::ios::app | std::ios::binary);
    for (const auto &record : records)
    {
        const std::string line = Tour::formatRecord(record);
        if (out)
        {
            out << line << '\n';
        }
        LOG_INFO("Focus tour: {}\n", line);
    }
}

std::string keyLookup(const std::string &setting)
{
    for (const auto &known : Tour::knownKeys())
    {
        if (known.setting == setting)
        {
            return Settings::SettingsManager::get().getString(setting, std::string(known.fallback));
        }
    }
    return {};
}

std::wstring wide(const std::string &utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    const int size = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), size);
    return out;
}

struct MonitorView
{
    Tour::Rect monitor;
    Tour::Rect work;
    unsigned dpi = 96;
};

/// The monitor holding @p rect, or the one under the pointer.
MonitorView monitorFor(const std::optional<Tour::Rect> &rect)
{
    HMONITOR handle = nullptr;
    if (rect)
    {
        const RECT r{rect->left, rect->top, rect->right, rect->bottom};
        handle = MonitorFromRect(&r, MONITOR_DEFAULTTONEAREST);
    }
    else
    {
        POINT cursor{};
        GetCursorPos(&cursor);
        handle = MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST);
    }
    MONITORINFO info{sizeof(info)};
    GetMonitorInfoW(handle, &info);
    UINT dpiX = 96;
    UINT dpiY = 96;
    if (FAILED(GetDpiForMonitor(handle, MDT_EFFECTIVE_DPI, &dpiX, &dpiY)))
    {
        dpiX = 96;
    }
    const auto toRect = [](const RECT &r) { return Tour::Rect{r.left, r.top, r.right, r.bottom}; };
    return MonitorView{toRect(info.rcMonitor), toRect(info.rcWork), dpiX};
}

bool captureViewUp()
{
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    return mode == KaiwaMode::OCR || mode == KaiwaMode::WatchSelect;
}

void stopShowing()
{
    FocusLayer::hide();
    requestTourHotkeys(false);
    g_wasRunning = false;
    g_lastStepId.clear();
}

void applyActions()
{
    auto &m = model();
    const auto now = Tour::Clock::now();
    FocusLayer::Action action = FocusLayer::takeAction();
#ifdef KAIWA_UI_TESTS
    if (action == FocusLayer::Action::None)
    {
        action = static_cast<FocusLayer::Action>(g_testPress.exchange(0));
    }
#endif
    switch (action)
    {
    case FocusLayer::Action::Next:
        m.next(now);
        break;
    case FocusLayer::Action::Skip:
        m.skip(now);
        break;
    case FocusLayer::Action::Leave:
        m.leave(now);
        break;
    case FocusLayer::Action::None:
        break;
    }
    switch (takeTourHotkey())
    {
    case TourHotkey::Skip:
        // On a step with nothing to do, the skip key moves on the same way
        // Next does - recorded as completed, not skipped, because there was
        // nothing to skip.
        if (!m.next(now))
        {
            m.skip(now);
        }
        break;
    case TourHotkey::Leave:
        m.leave(now);
        break;
    case TourHotkey::None:
        break;
    }
}
} // namespace

void note(Tour::Event event, std::string_view detail)
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_events.emplace_back(event, std::string(detail));
}

void noteNoJapanese()
{
    std::lock_guard<std::mutex> lock(g_eventMutex);
    g_noJapanese = true;
}

void noteMode(KaiwaMode mode)
{
    if (mode == g_lastMode)
    {
        return;
    }
    g_lastMode = mode;
    if (mode == KaiwaMode::OCR)
    {
        note(Tour::Event::CaptureStarted);
    }
    else if (mode == KaiwaMode::WatchSelect)
    {
        note(Tour::Event::WatchStarted);
    }
}

void start(Tour::ChapterId chapter)
{
    auto &m = model();
    {
        // Anything that happened before the tour began is not an answer
        // to its first step.
        std::lock_guard<std::mutex> lock(g_eventMutex);
        g_events.clear();
        g_noJapanese = false;
    }
    m.start(chapter, Tour::Clock::now());
    LOG_INFO("Focus tour: started '{}' at step {}\n", Tour::chapterKey(chapter), m.stepIndex() + 1);
    if (chapter == Tour::ChapterId::Reading)
    {
        PracticePage::open();
    }
    persist();
}

void maybeAutoStart()
{
    if (g_autoStartChecked)
    {
        return;
    }
    g_autoStartChecked = true;
    const bool oldTourDone = Settings::SettingsManager::get().getBool("app.tour_done", false);
    if (Tour::shouldAutoStart(model().states(), oldTourDone))
    {
        start(Tour::ChapterId::Reading);
    }
}

bool running()
{
    return g_model && g_model->current() != nullptr;
}

void tick()
{
    if (!g_model)
    {
        return; // no tour this session
    }
    auto &m = *g_model;

    // Real actions first, then the learner's buttons and keys.
    std::vector<std::pair<Tour::Event, std::string>> events;
    bool noJapanese = false;
    {
        std::lock_guard<std::mutex> lock(g_eventMutex);
        events.swap(g_events);
        noJapanese = std::exchange(g_noJapanese, false);
    }
    const auto now = Tour::Clock::now();
    for (const auto &[event, detail] : events)
    {
        m.event(event, detail, now);
    }
    applyActions();
    flushRecords();
    persist();

    const Tour::Step *step = m.current();
    if (step == nullptr)
    {
        if (g_wasRunning)
        {
            LOG_INFO("Focus tour: closed\n");
            stopShowing();
        }
        return;
    }

    static bool s_noJapaneseShown = false;
    if (step->id != g_lastStepId)
    {
        g_lastStepId = step->id;
        s_noJapaneseShown = false;
    }
    if (noJapanese && step->capture)
    {
        s_noJapaneseShown = true;
    }
    g_wasRunning = true;

    // The practice page is what the reading steps stand on; closed while
    // they need it, it comes back.
    if (step->anchor == Tour::Anchor::PracticePage && !PracticePage::isOpen())
    {
        PracticePage::open();
    }

    const bool capture = step->capture && captureViewUp();
    const std::optional<Tour::Rect> lit = step->anchor.empty() ? std::nullopt : TourAnchors::find(step->anchor);
    const bool litOnScreen = lit.has_value();

    // Which words: while the capture view is up it IS the focus, and the
    // caption says what to do in it (research R7). Otherwise the caption
    // when the lit element is there, the waiting line when it is not yet.
    std::string body = KaiwaUI::Text::tr(step->caption);
    if (!capture && !step->anchor.empty() && !litOnScreen && !step->waiting.empty())
    {
        body = KaiwaUI::Text::tr(step->waiting);
    }
    if (step->capture && !capture && !step->waiting.empty())
    {
        body = KaiwaUI::Text::tr(step->waiting);
    }
    if (s_noJapaneseShown)
    {
        // Two paragraphs, each a whole phrase: never one sentence stitched
        // from two (spec 024, research R17 F9).
        body = std::string(KaiwaUI::Text::tr("tour.no_japanese")) + "\n\n" + KaiwaUI::Text::tr(step->waiting);
    }

    FocusLayer::CaptionView view;
    view.title = wide(KaiwaUI::Text::tr(step->title));
    view.body = wide(Tour::substituteKeys(body, keyLookup));
    view.position = KaiwaUI::Text::wide(KaiwaUI::Text::fill(
        "tour.step_of", {{"index", KaiwaUI::Text::number(static_cast<long long>(m.stepIndex()) + 1)},
                         {"count", KaiwaUI::Text::number(static_cast<long long>(m.stepCount()))}}));
    const bool last = m.stepIndex() + 1 >= m.stepCount();
    const std::string skipKey = keyLookup("hotkeys.tour_skip");
    const std::string leaveKey = keyLookup("hotkeys.tour_leave");
    if (!step->completes)
    {
        view.nextLabel = KaiwaUI::Text::wide(last ? KaiwaUI::Text::tr("tour.finish") : KaiwaUI::Text::tr("tour.next"));
    }
    else
    {
        view.skipLabel = KaiwaUI::Text::wide(KaiwaUI::Text::fill("tour.skip", {{"shortcut", skipKey}}));
    }
    view.leaveLabel = KaiwaUI::Text::wide(KaiwaUI::Text::fill("tour.leave", {{"shortcut", leaveKey}}));

    const MonitorView screen = monitorFor(lit);
    const int width = MulDiv(430, static_cast<int>(screen.dpi), 96);
    const Tour::Size size = FocusLayer::measureCaption(view, width, screen.dpi);

    std::optional<Tour::Rect> hole;
    if (lit && !capture)
    {
        const Tour::Rect cut = Tour::holeFor(*lit, screen.monitor, MulDiv(8, static_cast<int>(screen.dpi), 96));
        if (!cut.empty())
        {
            hole = cut;
        }
    }
    const Tour::Rect caption =
        Tour::placeCaption(hole, screen.work, size, MulDiv(14, static_cast<int>(screen.dpi), 96));

    // Dim only when there is something lit to leave undimmed. Dimming with
    // no hole would leave the learner nothing on screen that responds.
    const bool dim = hole.has_value();
    FocusLayer::show(screen.monitor, hole, caption, view, screen.dpi, dim);
    if (capture)
    {
        // The capture view was raised when it opened, possibly above the
        // caption: keep the caption on top of it.
        FocusLayer::raise();
    }
    requestTourHotkeys(true);
}

#ifdef KAIWA_UI_TESTS
void pressForTests(int action)
{
    g_testPress.store(action);
}
#endif

void shutdown()
{
    flushRecords();
    persist();
    FocusLayer::shutdown();
    PracticePage::shutdown();
    requestTourHotkeys(false);
}

} // namespace FocusTour
