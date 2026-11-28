/**
 * @file tour_window.cc
 * @brief The tour on its pretend screen (spec 031 T009, T023). See the header.
 *
 * One step at a time: the step's pretend screen is set up, its
 * demonstration plays once (the pretend pointer, the shortcut shown as key
 * caps), the screen is put back, and the step waits for the learner to do
 * the same thing on it (FR-006, FR-007). Acting during the demonstration
 * stops it and counts (FR-008). Show again, Skip and Leave are a click or a
 * key away (FR-009).
 */

#include "tour_window.hh"

#include "kaiwa/platform/platform.hh"
#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"
#include "tour/tour_chapters.hh"
#include "tour/tour_demos.hh"
#include "tour/tour_keys.hh"
#include "tour/tour_mock.hh"
#include "tour/tour_screen.hh"
#include "tour/tour_screen_state.hh"
#include "tour/tour_timeline.hh"
#include "tour_script.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "window_show.hh"

#include <cstdint>
#include <GLFW/glfw3.h>

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace ui = KaiwaUI::Text;

namespace Tour::Window
{

namespace
{
constexpr int32_t kDefaultWidth = 960;  // [H]
constexpr int32_t kDefaultHeight = 640; // [H]
/// Below this the canvas is not drawn: captions and the pretend card could
/// not be read, so the tour asks for a larger window instead [H].
constexpr float kMinimumCanvasWidth = 640.0f;
constexpr float kMinimumCanvasHeight = 400.0f;
/// Under the canvas's own minimum the window may still be made: the line
/// asking for more room has to be drawable.
constexpr int32_t kWindowMinWidth = 420;
constexpr int32_t kWindowMinHeight = 300;

struct Session
{
    std::unique_ptr<Model> model;
    PretendScreen screen;
    ScreenDrawState draw;
    SceneGeometry geometry;
    Canvas canvas;
    /// The step whose screen and demonstration are set up.
    std::string shownStep;
    int32_t shownIndex = -1;
    /// The demonstration, once the scene is drawn and its geometry known.
    std::optional<Timeline> demo;
    bool demoPending = false;
    bool demoDone = true;
    float demoStart = 0.0f;
    std::size_t demoEventsApplied = 0;
    std::chrono::steady_clock::time_point requested;
    std::optional<double> openedMs;
    bool openedLogged = false;
    bool canvasShown = false;
    int32_t savedWidth = 0;
    int32_t savedHeight = 0;
    bool entering = true;
    /// A second start asked for the window: done on the next frame, on the
    /// thread that owns the window.
    bool forwardPending = false;
    /// When the pretend video last changed its subtitle.
    float lastSubtitle = 0.0f;
    /// Opened part-way: until the learner moves on, the caption bar offers
    /// to start the chapter over (T038).
    bool resumed = false;
};

std::unique_ptr<Session> g_session;

float clockNow()
{
    return static_cast<float>(ImGui::GetTime());
}

Clock::time_point wallNow()
{
    return Clock::now();
}

std::string settingShortcut(const std::string &setting)
{
    for (const auto &known : knownKeys())
    {
        if (known.setting == setting)
        {
            return Settings::SettingsManager::get().getString(setting, std::string(known.fallback));
        }
    }
    return Settings::SettingsManager::get().getString(setting, "");
}

/// A setting's shortcut as the learner's system writes it (FR-010).
std::string shownKey(const std::string &setting)
{
    const std::string binding = settingShortcut(setting);
    return binding.empty() ? std::string() : shownShortcut(binding);
}

ChapterStates loadStates()
{
    ChapterStates states;
    auto &settings = Settings::SettingsManager::get();
    for (const ChapterId id : {ChapterId::Reading, ChapterId::Card, ChapterId::Watch, ChapterId::Everything})
    {
        states[id] = stateFromString(settings.getString(std::string("tour.") + chapterKey(id), "not_started"));
    }
    return states;
}

void saveStates(const ChapterStates &states)
{
    auto &settings = Settings::SettingsManager::get();
    bool changed = false;
    for (const auto &[id, state] : states)
    {
        const std::string key = std::string("tour.") + chapterKey(id);
        const std::string value = stateToString(state);
        if (settings.getString(key, "") != value)
        {
            settings.setString(key, value);
            changed = true;
        }
    }
#ifndef KAIWA_UI_TESTS
    if (changed)
    {
        KaiwaUI::Tasks::saveSettings();
    }
#else
    (void)changed;
#endif
}

/// Append @p records to `tour_record.txt` beside the learner's databases
/// (FR-022). Local only; nothing is sent anywhere. Written on the Local
/// lane, which runs in the order asked, so the lines stay in the order the
/// steps happened; and finishes what it was asked at shutdown, so the
/// "quit" line main.cc leaves with is written too.
void appendRecords(const std::vector<StepRecord> &records)
{
    if (records.empty())
    {
        return;
    }
    std::vector<std::string> lines;
    lines.reserve(records.size());
    for (const auto &record : records)
    {
        lines.push_back(formatRecord(record));
        LOG_INFO("Tour: {}\n", lines.back());
    }
    KaiwaUI::Tasks::run(
        [lines]
        {
            // The path too: finding it can make the folder.
            const auto path = std::filesystem::path(Settings::getUserDatabasePath()).parent_path() / "tour_record.txt";
            std::ofstream out(path, std::ios::app | std::ios::binary);
            for (const auto &line : lines)
            {
                if (out)
                {
                    out << line << '\n';
                }
            }
        });
}

/// The steps' records since the last flush, and the chapters' progress.
void flushRecords()
{
    if (!g_session || !g_session->model)
    {
        return;
    }
    const auto records = g_session->model->takeRecords();
    if (records.empty())
    {
        return;
    }
    appendRecords(records);
    saveStates(g_session->model->states());
}

/// Put the screen as the current step starts it, and queue its
/// demonstration (built once the scene is drawn).
void showStep()
{
    Session &s = *g_session;
    const Step *step = s.model->current();
    if (step == nullptr)
    {
        return;
    }
    const bool firstStep = s.shownStep.empty();
    s.shownStep = step->id;
    s.shownIndex = s.model->stepIndex();
    // The word the learner pointed at stays the card's word: the card step
    // shows their word, not the script's.
    const std::optional<std::string> learnersWord = s.screen.cardWord;
    const int32_t subtitle = s.screen.subtitle;
    // The pretend theme is the tour's for the whole visit: switched in the
    // pretend Settings, it stays switched in the next step.
    const bool pretendDark = firstStep ? kaiwaThemeMode() == KaiwaThemeMode::Dark : s.screen.pretendDark;
    s.screen = PretendScreen::fromScene(step->scene, pretendDark);
    if (learnersWord && s.screen.cardWord)
    {
        s.screen.cardWord = learnersWord;
    }
    // The pretend video does not start over with each step.
    s.screen.subtitle = subtitle;
    s.draw = ScreenDrawState{};
    // The last frame's geometry is the last scene's: the demonstration waits
    // for this one to be drawn.
    s.geometry = SceneGeometry{};
    s.demo.reset();
    s.demoPending = !step->demo.empty();
    s.demoDone = step->demo.empty();
    s.demoEventsApplied = 0;
}

/// "Name:detail" back into an event.
std::optional<std::pair<Event, std::string>> readDemoEvent(const std::string &text)
{
    const std::size_t colon = text.find(':');
    const std::string name = text.substr(0, colon);
    const std::string detail = colon == std::string::npos ? std::string() : text.substr(colon + 1);
    static const std::pair<const char *, Event> kNames[] = {
        {"ShortcutPressed", Event::ShortcutPressed},
        {"BoxOverText", Event::BoxOverText},
        {"BoxMissedText", Event::BoxMissedText},
        {"WordPointed", Event::WordPointed},
        {"CardOpened", Event::CardOpened},
        {"PitchPointed", Event::PitchPointed},
        {"StrokesPointed", Event::StrokesPointed},
        {"KanjiPageOpened", Event::KanjiPageOpened},
        {"ExamplesOpened", Event::ExamplesOpened},
        {"HearItClicked", Event::HearItClicked},
        {"SubtitleBoxDrawn", Event::SubtitleBoxDrawn},
        {"SubtitleAdvanced", Event::SubtitleAdvanced},
        {"TrayIconClicked", Event::TrayIconClicked},
        {"SearchTyped", Event::SearchTyped},
        {"SettingsOpened", Event::SettingsOpened},
        {"SettingsThemeSwitched", Event::SettingsThemeSwitched},
    };
    for (const auto &[known, event] : kNames)
    {
        if (name == known)
        {
            return std::make_pair(event, detail);
        }
    }
    return std::nullopt;
}

void closeTour()
{
    flushRecords();
    g_session.reset();
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour)
    {
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }
}

/// After the model moved: the next step's screen, or the tour's end.
void afterModelMoved()
{
    flushRecords();
    if (!g_session->model->active())
    {
        // The chapter is done (or left): the tour closes. The chapter list
        // and what comes next are US5's.
        closeTour();
        return;
    }
    if (g_session->model->stepIndex() != g_session->shownIndex)
    {
        showStep();
    }
}

/// The learner did @p event on the pretend screen (or with a shortcut).
void learnerDid(Event event, const std::string &detail)
{
    Session &s = *g_session;
    if (!s.demoDone)
    {
        // Acting stops the demonstration and counts (FR-008): the screen is
        // put back as the step starts it, then the act lands on it.
        s.model->demoInterrupted();
        s.demoDone = true;
        s.demoPending = false;
        s.demo.reset();
        const Step *step = s.model->current();
        s.screen = PretendScreen::fromScene(step != nullptr ? step->scene : "page", s.screen.pretendDark);
    }
    s.screen.apply(event, detail, *mockSet(), clockNow());
    // The search step waits for a search that finds something, whatever
    // was typed to find it.
    const std::string said = event == Event::SearchTyped && !s.screen.searchResults.empty() ? "found" : detail;
    if (s.model->event(event, said, wallNow()))
    {
        afterModelMoved();
    }
}

void playDemo()
{
    Session &s = *g_session;
    if (s.demoPending && s.geometry.known)
    {
        const Step *step = s.model->current();
        s.demo = demoFor(step != nullptr ? step->demo : std::string(), s.geometry);
        s.demoPending = false;
        s.demoStart = clockNow();
        s.demoEventsApplied = 0;
    }
    if (!s.demo || s.demoDone)
    {
        return;
    }
    const Frame frame = s.demo->at(clockNow() - s.demoStart);
    for (; s.demoEventsApplied < frame.events.size(); ++s.demoEventsApplied)
    {
        if (const auto event = readDemoEvent(frame.events[s.demoEventsApplied]))
        {
            s.screen.apply(event->first, event->second, *mockSet(), clockNow());
        }
    }
    if (frame.finished)
    {
        // Watched to the end: the screen is put back, for the learner.
        s.model->demoWatched();
        s.demoDone = true;
        const Step *step = s.model->current();
        s.screen = PretendScreen::fromScene(step != nullptr ? step->scene : "page", s.screen.pretendDark);
        s.draw = ScreenDrawState{};
    }
}

/// The pretend video's subtitle changes every few seconds [H], as a video's
/// do, whatever the learner is doing; the reading line follows it, and the
/// follow step counts the subtitles it has followed (T030).
void tickVideo()
{
    constexpr float kSubtitleSeconds = 4.0f; // [H]
    Session &s = *g_session;
    if (s.screen.scene != Scene::Video)
    {
        s.lastSubtitle = clockNow();
        return;
    }
    if (clockNow() - s.lastSubtitle < kSubtitleSeconds)
    {
        return;
    }
    s.lastSubtitle = clockNow();
    s.screen.apply(Event::SubtitleAdvanced, {}, *mockSet(), clockNow());
    if (s.screen.stripFollowing &&
        s.model->event(Event::SubtitleAdvanced, std::to_string(s.screen.followed), wallNow()))
    {
        afterModelMoved();
    }
}

void showAgain()
{
    Session &s = *g_session;
    s.model->replayed();
    showStep();
}

/// The window as an ordinary one while the tour has it (TD-1): framed,
/// resizable, its size remembered.
void manageWindow()
{
    Session &s = *g_session;
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }
    glfwSetWindowTitle(overlayWindow, ui::tr("tour.window_title"));
    if (s.entering)
    {
        s.entering = false;
        auto &settings = Settings::SettingsManager::get();
        const int32_t width = std::max(kWindowMinWidth, settings.getInt("ui.tour.width", kDefaultWidth));
        const int32_t height = std::max(kWindowMinHeight, settings.getInt("ui.tour.height", kDefaultHeight));
        glfwSetWindowSizeLimits(overlayWindow, kWindowMinWidth, kWindowMinHeight, GLFW_DONT_CARE, GLFW_DONT_CARE);
        centerWindowOnCursorMonitor(overlayWindow, width, height);
        if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
        {
            restoreAndShow(overlayWindow);
        }
        glfwFocusWindow(overlayWindow);
        s.savedWidth = width;
        s.savedHeight = height;
    }
    glfwSetWindowOpacity(overlayWindow, 1.0f);

    // The learner's resize, remembered once the button is up.
    int32_t width = 0;
    int32_t height = 0;
    glfwGetWindowSize(overlayWindow, &width, &height);
    if ((width != s.savedWidth || height != s.savedHeight) && !ImGui::IsMouseDown(ImGuiMouseButton_Left) &&
        glfwGetWindowAttrib(overlayWindow, GLFW_MAXIMIZED) == GLFW_FALSE && width > 0 && height > 0)
    {
        s.savedWidth = width;
        s.savedHeight = height;
        auto &settings = Settings::SettingsManager::get();
        settings.setInt("ui.tour.width", width);
        settings.setInt("ui.tour.height", height);
#ifndef KAIWA_UI_TESTS
        KaiwaUI::Tasks::saveSettings();
#endif
    }
}

/// The caption bar: where the learner is, what to do, and the controls.
void drawCaption(const Step &step)
{
    Session &s = *g_session;
    const bool showOnly = !step.completes.has_value();
    const char *next = ui::label("tour.window.next");
    const char *again = ui::label("tour.window.show_again");
    const char *skip = ui::label("tour.window.skip");
    const char *leaveLabel = ui::label("tour.window.leave");
    const char *over = ui::label("tour.window.start_over");
    const ImGuiStyle &style = ImGui::GetStyle();
    const auto width = [&style](const char *label)
    { return ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f; };
    float total = width(leaveLabel) + width(skip) + style.ItemSpacing.x;
    if (!step.demo.empty())
    {
        total += width(again) + style.ItemSpacing.x;
    }
    if (showOnly)
    {
        total += width(next) + style.ItemSpacing.x;
    }
    if (s.resumed)
    {
        total += width(over) + style.ItemSpacing.x;
    }

    // The controls on the right, one row; the words on the left, wrapped
    // short of them.
    const ImVec2 start = ImGui::GetCursorPos();
    const float right = start.x + ImGui::GetContentRegionAvail().x;
    const float controlsX = std::max(start.x, right - total);
    ImGui::SetCursorPos(ImVec2(controlsX, start.y));
    bool moved = false;
    bool left = false;
    bool startOver = false;
    if (s.resumed)
    {
        startOver = kaiwaButton(over);
        ImGui::SameLine();
    }
    if (showOnly)
    {
        if (kaiwaPrimaryButton(next) || ImGui::IsKeyPressed(ImGuiKey_Enter, false))
        {
            moved = s.model->next(wallNow());
        }
        ImGui::SameLine();
    }
    if (!step.demo.empty())
    {
        if (kaiwaButton(again))
        {
            showAgain();
        }
        ImGui::SameLine();
    }
    if (kaiwaButton(skip) && !moved)
    {
        moved = s.model->skip(wallNow());
    }
    ImGui::SameLine();
    if (kaiwaButton(leaveLabel) || ImGui::IsKeyPressed(ImGuiKey_Escape, false))
    {
        left = true;
    }
    const float controlsBottom = ImGui::GetItemRectMax().y - ImGui::GetWindowPos().y;

    ImGui::SetCursorPos(start);
    const std::string where =
        ui::fill("tour.step_of", {{"index", ui::number(static_cast<int64_t>(s.model->stepIndex()) + 1)},
                                  {"count", ui::number(static_cast<int64_t>(s.model->stepCount()))}});
    ImGui::TextDisabled("%s", where.c_str());
    const std::string caption = substituteKeys(ui::tr(step.caption.c_str()), shownKey);
    ImGui::PushTextWrapPos(std::max(start.x + 1.0f, controlsX - style.ItemSpacing.x * 2.0f));
    ImGui::TextUnformatted(caption.c_str());
    ImGui::PopTextWrapPos();
    if (ImGui::GetCursorPosY() < controlsBottom + style.ItemSpacing.y)
    {
        ImGui::SetCursorPosY(controlsBottom + style.ItemSpacing.y);
    }

    if (left)
    {
        leave();
        return;
    }
    if (startOver)
    {
        s.resumed = false;
        s.model->startOver(wallNow());
        saveStates(s.model->states());
        showStep();
        return;
    }
    if (moved)
    {
        s.resumed = false;
        afterModelMoved();
    }
}

/// The learner's own shortcuts, pressed while the tour has the keyboard.
void readShortcuts()
{
    const bool mac = ImGui::GetIO().ConfigMacOSXBehaviors;
    if (const ImGuiKeyChord capture = chordOf(settingShortcut("hotkeys.capture"), mac);
        capture != 0 && ImGui::IsKeyChordPressed(capture))
    {
        learnerDid(Event::ShortcutPressed, "capture");
    }
    else if (const ImGuiKeyChord watch = chordOf(settingShortcut("hotkeys.watch"), mac);
             watch != 0 && ImGui::IsKeyChordPressed(watch))
    {
        learnerDid(Event::ShortcutPressed, "watch");
    }
}
} // namespace

void start(ChapterId chapter)
{
    RECORD_CALL();
    if (mockSet() == nullptr)
    {
        // The reason is in the log already (tour_mock.cc).
        Log::get().log(TraceSeverity::error, "Tour: cannot start without its mock set");
        return;
    }
    if (g_session)
    {
        flushRecords();
    }
    g_session = std::make_unique<Session>();
    g_session->requested = std::chrono::steady_clock::now();
    g_session->model = std::make_unique<Model>(pretendScript(), loadStates());
    g_session->model->start(chapter, wallNow());
    if (!g_session->model->active())
    {
        g_session.reset();
        return;
    }
    g_session->resumed = g_session->model->stepIndex() > 0;
    showStep();
    saveStates(g_session->model->states());
    LOG_INFO("Tour: {} chapter, step {}\n", chapterKey(chapter), g_session->model->stepIndex());
    kaiwaCurrentMode.store(KaiwaMode::Tour, std::memory_order_relaxed);
}

void startWhereLeft()
{
    const ChapterStates states = loadStates();
    const ChapterId order[] = {ChapterId::Reading, ChapterId::Card, ChapterId::Watch, ChapterId::Everything};
    for (const ChapterId id : order)
    {
        const auto it = states.find(id);
        if (it != states.end() && it->second.status == ChapterStatus::InProgress)
        {
            start(id);
            return;
        }
    }
    for (const ChapterId id : order)
    {
        const auto it = states.find(id);
        if (it == states.end() || it->second.status == ChapterStatus::NotStarted)
        {
            start(id);
            return;
        }
    }
    start(ChapterId::Reading);
}

bool open()
{
    return g_session != nullptr;
}

void maybeAutoStart()
{
    static bool checked = false;
    if (checked)
    {
        return;
    }
    // Not before the corpus check has answered: it is read in the
    // background now (first_run_window.cc), and a newcomer's first frames
    // used to find setup raised before the tour could open over it.
    if (!corpusStateKnown())
    {
        return;
    }
    checked = true;
    const bool oldTourDone = Settings::SettingsManager::get().getBool("app.tour_done", false);
    if (shouldAutoStart(loadStates(), oldTourDone))
    {
        LOG_INFO("Tour: opening by itself for a newcomer\n");
        start(ChapterId::Reading);
    }
}

void leave(const std::string &reason)
{
    if (!g_session)
    {
        return;
    }
    if (g_session->model->current() != nullptr)
    {
        // The record's reason column says why, when it was not the learner's
        // own Leave (FR-022).
        g_session->model->leave(wallNow());
        if (!reason.empty())
        {
            auto records = g_session->model->takeRecords();
            for (auto &record : records)
            {
                record.reason = reason;
            }
            appendRecords(records);
        }
    }
    saveStates(g_session->model->states());
    closeTour();
}

void onShortcut(int32_t hotkeyId)
{
    if (!g_session)
    {
        return;
    }
    if (hotkeyId == HOTKEY_CAPTURE_SCREEN)
    {
        learnerDid(Event::ShortcutPressed, "capture");
    }
    else if (hotkeyId == HOTKEY_WATCH)
    {
        learnerDid(Event::ShortcutPressed, "watch");
    }
}

void bringForward()
{
    if (g_session)
    {
        g_session->forwardPending = true;
    }
}

void draw()
{
    RECORD_CALL();
    if (!g_session)
    {
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        return;
    }
    Session &s = *g_session;
    manageWindow();
    if (s.forwardPending)
    {
        s.forwardPending = false;
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }
    {
        int32_t fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }
    if (glfwWindowShouldClose(overlayWindow))
    {
        // The window's own close: the same as leaving (spec edge case).
        glfwSetWindowShouldClose(overlayWindow, GLFW_FALSE);
        leave("closed");
        return;
    }

    kaiwaClearToGround();
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(viewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(viewport->WorkSize, ImGuiCond_Always);
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                                        ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse;
    ImGui::Begin(ui::label("tour.window_title", "KaiwaLensTour"), nullptr, kFlags);
    // The body text at the size the other screens use for theirs.
    kaiwaPushFontScale(0.5f);

    const Step *step = s.model->current();
    if (step == nullptr)
    {
        ImGui::PopFont();
        ImGui::End();
        closeTour();
        return;
    }
    drawCaption(*step);
    if (!g_session)
    {
        ImGui::PopFont();
        ImGui::End();
        return; // left from the caption bar
    }
    step = s.model->current();
    if (step == nullptr)
    {
        ImGui::PopFont();
        ImGui::End();
        return;
    }
    ImGui::Separator();

    readShortcuts();
    if (!g_session)
    {
        ImGui::PopFont();
        ImGui::End();
        return;
    }
    playDemo();
    tickVideo();
    if (!g_session)
    {
        ImGui::PopFont();
        ImGui::End();
        return;
    }

    // The canvas, scaled uniformly and letterboxed in what is left.
    const ImVec2 avail = ImGui::GetContentRegionAvail();
    const ImVec2 at = ImGui::GetCursorScreenPos();
    s.canvasShown = avail.x >= kMinimumCanvasWidth * 0.5f && avail.y >= kMinimumCanvasHeight * 0.5f &&
                    ImGui::GetIO().DisplaySize.x >= kMinimumCanvasWidth &&
                    ImGui::GetIO().DisplaySize.y >= kMinimumCanvasHeight;
    if (!s.canvasShown)
    {
        ImGui::TextWrapped("%s", ui::tr("tour.window.too_small"));
    }
    else
    {
        Canvas canvas;
        canvas.scale = std::min(avail.x / kCanvasWidth, avail.y / kCanvasHeight);
        canvas.origin = ImVec2(at.x + (avail.x - kCanvasWidth * canvas.scale) * 0.5f,
                               at.y + (avail.y - kCanvasHeight * canvas.scale) * 0.5f);
        ScreenContext context;
        context.set = mockSet();
        context.language = std::string(ui::currentCode());
        context.now = clockNow();
        std::optional<Frame> frame;
        if (s.demo && !s.demoDone)
        {
            frame = s.demo->at(clockNow() - s.demoStart);
        }
        context.demo = frame ? &*frame : nullptr;
        context.shortcutText = shownKey;
        switch (Kaiwa::Platform::session().system)
        {
        case Kaiwa::Platform::System::Windows:
            context.trayPlace = TrayPlace::TaskbarCorner;
            break;
        case Kaiwa::Platform::System::MacOS:
            context.trayPlace = TrayPlace::MenuBar;
            break;
        case Kaiwa::Platform::System::Linux:
            context.trayPlace = TrayPlace::TopBar;
            break;
        }
        context.shortcuts = activeHotkeys();
        s.canvas = canvas;
        // The body font back to the window's own for the canvas's measures.
        ImGui::PopFont();
        const auto acts = drawScreen(s.screen, canvas, context, s.geometry, s.draw);
        kaiwaPushFontScale(0.5f);
        for (const auto &act : acts)
        {
            if (!g_session)
            {
                break;
            }
            learnerDid(act.event, act.detail);
        }
    }
    ImGui::PopFont();
    ImGui::End();

    if (g_session && !g_session->openedLogged)
    {
        g_session->openedLogged = true;
        g_session->openedMs =
            std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_session->requested).count();
        LOG_INFO("Tour: opened in {:.0f} ms\n", *g_session->openedMs);
    }
}

Snapshot snapshot()
{
    Snapshot out;
    if (!g_session)
    {
        return out;
    }
    const Session &s = *g_session;
    out.open = true;
    out.step = s.shownStep;
    out.stepIndex = s.model->stepIndex();
    out.stepCount = s.model->stepCount();
    out.demoPlaying = !s.demoDone;
    out.canvasShown = s.canvasShown;
    out.openedMs = s.openedMs;
    out.captureArmed = s.screen.captureArmed;
    out.popupsShown = s.screen.popupsShown;
    out.cardOpen = s.screen.cardWord.has_value();
    if (!s.geometry.textLines.empty())
    {
        const ImVec2 min = s.canvas.toScreen(s.geometry.textLines.front().min);
        const ImVec2 max = s.canvas.toScreen(s.geometry.textLines.front().max);
        out.lineMinX = min.x;
        out.lineMinY = min.y;
        out.lineMaxX = max.x;
        out.lineMaxY = max.y;
    }
    if (!s.geometry.words.empty())
    {
        const ImVec2 word = s.canvas.toScreen(s.geometry.words.front().at.centre());
        out.wordX = word.x;
        out.wordY = word.y;
    }
    for (const auto &[name, rect] : s.geometry.parts)
    {
        const ImVec2 centre = s.canvas.toScreen(rect.centre());
        out.parts[name] = {centre.x, centre.y};
    }
    out.cardPage = static_cast<int32_t>(s.screen.cardPage);
    out.resumed = s.resumed;
    return out;
}

} // namespace Tour::Window
