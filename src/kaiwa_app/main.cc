#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include <stdio.h>
#include <thread>
#include <iostream>
#include <csignal>

#include "glad/glad.h"
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include <Windows.h>
#include <Shellapi.h>
#include <Wtsapi32.h>
#include "rc.hpp"
#include "logger/log.hpp"
#include "kaiwalens.hpp"
#include <gdiplus.h>
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include "kaiwa_snippet.hpp"
#include "jtext/jtext_widget.hpp"
#include "ocr_popups.hpp"
#include "popup_host_window.hpp"
#include "lookup_log.hpp"
#include "nihongo/grammar/constructions.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include "speech.hpp"
#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "welcome_window.hpp"
#include "kaiwa_runtime.hpp"
#include <nihongo/kotoba_battle.hpp>

#include "settings/manager.hpp"
#include <filesystem>
#include "dicts/game_corpus.hpp"
#include "focus_tour.hpp"
#include "tour_anchors.hpp"
#include "ui_text.hpp"
#include "focus_layer.hpp"
#include "practice_page.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"
#include "metrics/profiler.hpp"

INCBIN(FontNotoSans, "fonts/NotoSansJP-Regular.ttf");

namespace
{
using json = nlohmann::json;

void SignalHandler(int signum)
{
    LOG_DEBUG("Signal received: {}\n", signum);
    isAppRunning = false;
    glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
    glfwPostEmptyEvent();
}

TraceType logTypeFromName(const std::string &name)
{
    if (name == "console")
    {
        return TraceType::console;
    }
    if (name == "devnull" || name == "none")
    {
        return TraceType::devnull;
    }
    return TraceType::file;
}

TraceSeverity logSeverityFromName(const std::string &name)
{
    if (name == "verbose")
    {
        return TraceSeverity::verbose;
    }
    if (name == "debug")
    {
        return TraceSeverity::debug;
    }
    if (name == "warning")
    {
        return TraceSeverity::warning;
    }
    if (name == "error")
    {
        return TraceSeverity::error;
    }
    if (name == "critical")
    {
        return TraceSeverity::critical;
    }
    return TraceSeverity::info;
}

/// What the tray icon says on hover: the name and the running version, then
/// whatever the app is currently doing.
///
/// The version belongs here because this is the only place it is visible
/// without opening a window. "Which build am I running?" is the first
/// question any bug report has to answer, and before this the tooltip said
/// "KaiwaLens" and nothing else.
std::wstring trayTooltip(const std::string &status)
{
    std::wstring tip = KaiwaUI::Text::wide(KaiwaUI::Text::fill("tray.tip.title", {{"version", KAIWA_VERSION}}));
    if (!status.empty())
    {
        tip += L'\n';
        tip += KaiwaUI::Text::wide(status);
    }
    // szTip is a fixed 128-unit buffer. Truncating the STATUS rather than the
    // whole string keeps the version readable on a narrow tooltip. Counted
    // in UTF-16 units now, which is what the buffer holds.
    constexpr std::size_t kMax = sizeof(nid.szTip) / sizeof(nid.szTip[0]) - 1;
    if (tip.size() > kMax)
    {
        tip.resize(kMax);
    }
    return tip;
}

void setTrayTooltip(const std::string &status)
{
    const std::wstring tip = trayTooltip(status);
    wcsncpy(nid.szTip, tip.c_str(), std::size(nid.szTip) - 1);
    nid.szTip[std::size(nid.szTip) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

/// The tooltip's second line, kept as its phrase and value rather than as
/// text, so a language switch can word it again (FR-019).
std::string g_trayStatusKey;
std::string g_trayStatusEngine;

void setTrayStatus(const char *key, const std::string &engine)
{
    g_trayStatusKey = key;
    g_trayStatusEngine = engine;
    setTrayTooltip(KaiwaUI::Text::fill(key, {{"engine", engine}}));
}

/// What Windows draws for us - the tray tooltip, the practice page's title
/// and the tour caption's - worded again after a language switch. ImGui's
/// windows look their text up every frame; these keep what they were given.
/// The tray menu is built when it opens, and balloons when shown.
void refreshNativeText()
{
    setTrayTooltip(g_trayStatusKey.empty() ? std::string()
                                           : KaiwaUI::Text::fill(g_trayStatusKey, {{"engine", g_trayStatusEngine}}));
    PracticePage::refreshText();
    FocusLayer::refreshText();
}
} // namespace

void showTrayBalloon(const std::string &title, const std::string &text)
{
    RECORD_CALL();
    NOTIFYICONDATAW balloon = nid;
    balloon.uFlags = NIF_INFO;
    balloon.dwInfoFlags = NIIF_WARNING;
    wcsncpy(balloon.szInfoTitle, KaiwaUI::Text::wide(title).c_str(), std::size(balloon.szInfoTitle) - 1);
    balloon.szInfoTitle[std::size(balloon.szInfoTitle) - 1] = L'\0';
    wcsncpy(balloon.szInfo, KaiwaUI::Text::wide(text).c_str(), std::size(balloon.szInfo) - 1);
    balloon.szInfo[std::size(balloon.szInfo) - 1] = L'\0';
    Shell_NotifyIconW(NIM_MODIFY, &balloon);
}

namespace
{

static void glfw_error_callback(int error, const char *description)
{
    LOG_DEBUG("Glfw Error {}: {}\n", error, description);
}
} // namespace

// int WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
int main()
{
    RECORD_CALL();
    // The handshake with the installer: kaiwa.iss waits for this named
    // mutex to disappear before touching files. The OS frees it at
    // process death — no PID plumbing, no orphaned lock. Deliberately
    // leaked; it must live exactly as long as the process.
    CreateMutexA(nullptr, FALSE, "KaiwaLensRunning");
    // The same mutex says whether a copy is already up. A second one
    // would register the same hotkeys, add a second tray icon and run its
    // own OCR over the first's popups. Read here, before any other call
    // can replace the error code.
    const bool alreadyRunning = GetLastError() == ERROR_ALREADY_EXISTS;

    // Library init is explicit now — loading kaiwa_core no longer parses
    // config under the loader lock (#366). The block below then overrides
    // with this shell's own preferences, exactly as it always has.
    kaiwaCoreInit();

    // Honour the configured destination and verbosity. This is a windowed binary
    // with no console attached, so console output would go nowhere: log to file
    // unless the configuration explicitly asks otherwise.
    // A second copy leaves the log alone: it is the first one's.
    if (!alreadyRunning)
    {
        const auto &settings = Settings::SettingsManager::get();
        Log::get().configure(logTypeFromName(settings.getString("log_type", "file")));
        Log::get().set_level(logSeverityFromName(settings.getString("log_level", "info")));
    }

    // The interface language (spec 024): the learner's choice, else Windows'
    // display language if KaiwaLens has it released, else English. Logged
    // with the reason, so a report of wrong text can be read against it.
    KaiwaUI::Text::init();

    if (alreadyRunning)
    {
        // Said in a box rather than silently: the user double-clicked and
        // saw nothing happen. Wide, so it survives any code page.
        MessageBoxW(nullptr, KaiwaUI::Text::wide(KaiwaUI::Text::tr("common.already_running")).c_str(),
                    KaiwaUI::Text::wide(KaiwaUI::Text::tr("common.app_name")).c_str(), MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    // A corpus downloaded last session waits beside the live one; this is
    // the only moment nothing has the live one open, so it goes in now.
    // Before the snippet processor, the grammar warm-up, the tokenizer -
    // all of which open it. See DictManagement::CorpusInstall for why the
    // download does not simply replace the file while running.
    {
        const auto installed = DictManagement::settleCorpusFiles(Settings::getMainDatabasePath());
        if (installed.attempted && !installed.ok)
        {
            LOG_INFO("Staged corpus not installed this start: {}\n", installed.error);
        }
    }

    HWND mainHhiddenWindow = CreateHiddenWindow();
    if (mainHhiddenWindow == nullptr)
    {
        LOG_DEBUG("Window creation failed.\n");
        return 0;
    }

    if (!WTSRegisterSessionNotification(mainHhiddenWindow, NOTIFY_FOR_ALL_SESSIONS))
    {
        return 1;
    }

    if (AddClipboardFormatListener(mainHhiddenWindow))
    {
        LOG_DEBUG("Clipboard listener added\n");
    }
    else
    {
        LOG_DEBUG("Failed to add clipboard listener\n");
    }

    LOG_INFO("=== KaiwaLens Hotkeys ===\n");
    std::thread hotkeyThread(systemHotkeyListener); // logs each registration
    hotkeyThread.detach();

    ULONG_PTR gdiplusToken;
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);
    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit())
    {
        return 1;
    }

    overlayWindow = captureOverlayInit();

    HICON hIcon = LoadIcon(GetModuleHandle(nullptr), MAKEINTRESOURCE(AppIcon));
    SendMessage(glfwGetWin32Window(overlayWindow), WM_SETICON, ICON_SMALL, (LPARAM)hIcon);
    nid.cbSize = sizeof(NOTIFYICONDATAW);
    nid.hWnd = mainHhiddenWindow;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = hIcon;
    {
        // Registered WITH the version already in it: the icon exists for a
        // while before OCR reports in, and hovering during that window used
        // to show a bare name.
        const std::wstring tip = trayTooltip("");
        wcsncpy(nid.szTip, tip.c_str(), std::size(nid.szTip) - 1);
        nid.szTip[std::size(nid.szTip) - 1] = L'\0';
    }
    Shell_NotifyIconW(NIM_ADD, &nid);

    if (!gladLoadGL())
    {
        LOG_DEBUG("Failed to initialize OpenGL loader!\n");
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui_ImplOpenGL3_Init("#version 330");

    // Before the first frame: every window reads its colours from the style,
    // so this has to be in place or the first frame flashes ImGui's default
    // dark over what is now a light application. The baseline is captured
    // first, because Kotoba Battle is handed it back below.
    kaiwaCaptureBaselineStyle();
    applyKaiwaThemeFromSettings();

    ImGuiIO &io = ImGui::GetIO();

    // UI-IMGUI-002: keyboard navigation is off in Dear ImGui until this flag
    // is set, and nothing else in the app set it. Without it there is no
    // tabbing between fields, no arrow keys through items and no Space/Enter
    // to activate - the whole keyboard contract UI-KBD-001 assumes. Nothing
    // here sets NoNavInputs or NoNav on a surface the user has to reach, so
    // the flag is the entire fix.
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;

    // UI-IMGUI-015: io.IniFilename defaults to "imgui.ini" RELATIVE TO THE
    // WORKING DIRECTORY, which is a window layout that remembers itself only
    // if you always launch from the same place. It does not: running the
    // build out of build/bin wrote one there while the installed copy had
    // another beside the executable, so the same app had two layouts and
    // neither was wrong.
    //
    // getAppDir() is the running executable's directory - the per-user
    // {userappdata} install, a portable copy, or the build tree - which is
    // where userdict.db3 already goes. Same anchor rather than a second
    // convention, and it does not move when the shell's directory does.
    //
    // Static because ImGui stores the pointer and never copies the string.
    static const std::string kIniPath =
        (std::filesystem::path(Settings::SettingsManager::get().getAppDir()) / "imgui.ini").string();
    io.IniFilename = kIniPath.c_str();

    // FONTS
    io.Fonts->Clear();
    // No glyph-range list. With a backend that creates textures on demand
    // (the OpenGL3 one sets ImGuiBackendFlags_RendererHasTextures), ImGui
    // 1.92 loads every glyph the font has as it is first drawn; the list
    // was read only by the legacy preload path, which never ran here
    // (imgui_draw.cpp, ImFontAtlasBuildLegacyPreloadAllGlyphRanges). The
    // UI host's kaiwa_l10n test checks Cyrillic, the status glyphs and
    // kana against the live atlas (spec 024, research R12).
    std::vector<BYTE> fontData(font_FontNotoSansSize);
    std::copy(font_FontNotoSansData, font_FontNotoSansData + font_FontNotoSansSize, fontData.begin());
    ImFontConfig fontCfg;
    fontCfg.FontDataOwnedByAtlas = false; // vector is the sole owner; ImGui must not free this pointer
    // The font's own vertical glyphs, reachable through aliases (spec 025 R12).
    JText::installVerticalFont(fontCfg, std::span<const uint8_t>(fontData.data(), fontData.size()));
    io.Fonts->AddFontFromMemoryTTF(reinterpret_cast<void *>(fontData.data()), font_FontNotoSansSize, 21.0f, &fontCfg)
        ->Scale = 2.0f;

    // OPENGLFW

    ImGui_ImplGlfw_InitForOpenGL(overlayWindow, true);
    glfwMakeContextCurrent(overlayWindow);
    // Pace the render loop to the display instead of spinning a core: this is a
    // background tray utility that is invisible most of the time.
    glfwSwapInterval(1);

    // THREADS — OCR engine
#ifdef KAIWA_HAS_PADDLEOCR
    {
        auto &sm = Settings::SettingsManager::get();
        auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
        ocrMgr.setCompletionCallback(
            []()
            {
                // In watch mode the loop consumes results itself and
                // must stay in Watch; flipping to OCR_result would
                // stop the capture loop after the first subtitle.
                KaiwaMode expected = kaiwaCurrentMode.load(std::memory_order_relaxed);
                if (expected != KaiwaMode::Watch)
                {
                    kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
                }
            });
        // Tokenize on the worker thread so the render thread only has to create the
        // popup windows when the result lands.
        ocrMgr.setResultPostProcessor(
            [](Kaiwa::OCR::OCREngineResult &result)
            {
                for (auto &item : result.items)
                {
                    item.display_text = tokenizeForDisplay(item.text);
                }
            });
        ocrMgr.start(sm);
        LOG_INFO("OCR engine: {} (loading in background)\n", ocrMgr.engineName());

        // The worker thread loads the models; the main loop refreshes this tooltip
        // once the engine reports ready.
        setTrayStatus(KaiwaUI::Text::key("tray.tip.loading"), ocrMgr.engineName());
    }
#else
    std::thread poller(ocrProcessorThread);
    poller.detach();
#endif
    // Pre-initialize SnippetProcessor so first OCR click doesn't stall.
    SnippetProcessor::get();

    // ── The rest of the first-use cost, paid here (field report 2026-09-06)
    //
    // The word card builds a ConstructionFinder, a WordAnalyzer and a
    // LookupLog as function-local statics inside its DRAW path, so the first
    // hover loaded Lua modules and opened the user database on the UI thread
    // while the window was already on screen with nothing in it. That is what
    // made the first card slow and its window black - a blocked frame, not a
    // rendering fault.
    //
    // Warming different instances still pays the expensive part exactly once:
    // what costs is the Lua module load and the database open, both global.
    // Detached, because nothing waits for it - a hover arriving mid-warm-up
    // simply queues behind the same Lua lock it would have taken anyway.
    std::thread(
        []
        {
            try
            {
                const auto started = std::chrono::steady_clock::now();
                Grammar::ConstructionFinder().find("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xa6"); // 食べて
                Grammar::WordAnalyzer().analyze("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");    // 食べる
                Notes::LookupLog().stats("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
                // COM + SAPI enumeration, which used to happen in the card's
                // first frame.
                KaiwaUI::Speech::primeJapaneseVoiceAvailability();
                const auto ms =
                    std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                        .count();
                LOG_INFO("Warm-up: grammar and lookup log ready in {} ms\n", ms);
            }
            catch (const std::exception &e)
            {
                // A warm-up that fails must not take the app with it: the
                // first hover then pays what it always used to.
                LOG_INFO("Warm-up skipped: {}\n", e.what());
            }
        })
        .detach();

    // Check for application updates in the background.
    startBackgroundUpdateCheck();

    // What this launch has earned: the tour on a copy nobody has used, the
    // release notes after an update, nothing at all the rest of the time.
    // Decided once, here, after the settings are loaded.
    KaiwaUI::Welcome::armAtStartup();

    std::signal(SIGTERM, SignalHandler);
    std::signal(SIGINT, SignalHandler);
    MinimizeToTray(glfwGetWin32Window(overlayWindow));

    // MAIN LOOP
    LOG_DEBUG("Entering main loop...\n");
    std::uint32_t nativeTextGeneration = KaiwaUI::Text::generation();
#ifdef KAIWA_HAS_PADDLEOCR
    bool ocrStatusPublished = false;
#endif
    while (isAppRunning)
    {
#ifdef KAIWA_HAS_PADDLEOCR
        if (!ocrStatusPublished)
        {
            auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
            if (ocrMgr.isReady())
            {
                setTrayStatus(KaiwaUI::Text::key("tray.tip.ready"), ocrMgr.engineName());
                ocrStatusPublished = true;
            }
        }
#endif

        // Hotkey registration failures are raised here so the balloon comes from
        // the thread that owns the tray icon (#283).
        if (std::vector<std::pair<std::string, std::string>> hotkeyFailures; takeHotkeyFailures(hotkeyFailures))
        {
            // Worded here, when shown: one whole line per shortcut, each a
            // phrase with its values in it (spec 024, research R17 F7).
            std::string body = KaiwaUI::Text::tr("tray.hotkey_unavailable.body");
            for (const auto &[combo, what] : hotkeyFailures)
            {
                body += '\n';
                body += KaiwaUI::Text::fill("tray.hotkey_unavailable.item",
                                            {{"shortcut", combo}, {"action", KaiwaUI::Text::tr(what)}});
            }
            showTrayBalloon(KaiwaUI::Text::tr("tray.hotkey_unavailable.title"), body);
        }

        // A language switch in Settings: ImGui's windows follow on their
        // next frame, and what Windows draws for us is worded again here.
        if (const std::uint32_t textGeneration = KaiwaUI::Text::generation(); textGeneration != nativeTextGeneration)
        {
            nativeTextGeneration = textGeneration;
            refreshNativeText();
        }

        MSG msg;
        while (PeekMessage(&msg, nullptr, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                isAppRunning = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessage(&msg);
        }
        if (!isAppRunning)
        {
            break;
        }

        glfwPollEvents();

        // The tour asks the user to press a real shortcut, and while they
        // are doing it the tour is not the window being drawn. This is how
        // it learns the step was completed.
        FocusTour::noteMode(kaiwaCurrentMode.load(std::memory_order_relaxed));

        // First run: no usable corpus yet. Raise setup from Idle rather than
        // letting the user meet an overlay that silently finds nothing (#311).
        // Only from Idle, so it never steals a capture or a lookup in progress.
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && firstRunSetupNeeded())
        {
            kaiwaCurrentMode.store(KaiwaMode::FirstRun, std::memory_order_relaxed);
        }
        // And only once there IS a corpus: a tour of a product that cannot
        // look anything up yet would teach a shortcut that finds nothing.
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && KaiwaUI::Welcome::active())
        {
            kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
        }
        // The dictionaries are in and nothing else wants the screen: a
        // newcomer's focus tour starts here (FR-017). Decided once per
        // session inside, so this costs a flag test every other frame.
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && !FocusTour::running())
        {
            FocusTour::maybeAutoStart();
        }

        // Handle OS close request (X button on decorated window, Alt+F4, etc.)
        // Clear the flag and return to Idle rather than exiting the app.
        if (glfwWindowShouldClose(overlayWindow))
        {
            glfwSetWindowShouldClose(overlayWindow, GLFW_FALSE);
            glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
            glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        }

        // ─── One frame per iteration, owned here ──────────────────────
        //
        // Each draw*Window used to open and close its own ImGui frame. That
        // made every one of them responsible for a three-call prologue and a
        // three-call epilogue, and a window that forgot did not assert - it
        // dereferenced a window that was never begun and the application
        // closed with no message. drawKaiwa_appUpdatePrompt forgot, from the
        // day it was written, and nobody could see it until the update URL
        // was fixed and the prompt became reachable.
        //
        // The loop owns the frame now and the windows only draw, which is
        // also what makes them testable: imgui_test_engine drives a host
        // loop exactly like this one.
        //
        // Transparent by default because that is the overlay's resting
        // state; a window that wants a ground paints one during its draw
        // (kaiwaClearToGround), and the glClear below picks it up.
        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        ImGui_ImplOpenGL3_NewFrame();
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();
        // What ImGui items reported last frame is forgotten: this frame's
        // draws say where the focus tour's anchors are now.
        TourAnchors::beginFrame();

        {
            const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
            if (mode == KaiwaMode::OCR || mode == KaiwaMode::WatchSelect)
            {
                drawOCR_UI(); // same rubber-band selection for one-shot and watch
            }
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::OCR_result)
        {
            drawOCR_Results();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch)
        {
            drawKaiwa_watchWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
        {
            drawKaiwa_wordInfoWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Dictionary)
        {
            drawKaiwa_dictionaryWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Settings)
        {
            drawKaiwa_settingsWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::FirstRun)
        {
            drawKaiwa_firstRunWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Welcome)
        {
            KaiwaUI::Welcome::draw();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::GrammarAnalysis)
        {
            drawKaiwa_grammarWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::AnkiDeckBrowser)
        {
            drawKaiwa_ankiDeckWindow();
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::KotobaBattle)
        {
            // The game is exempt from the application theme. Its dark board is
            // an identity, not a preference - it is the look this restyle was
            // asked to imitate - so it gets ImGui's untouched style back and
            // paints itself exactly as it always has. Swapped HERE rather than
            // inside the draw function, which is long and returns early in
            // several places; here the restore cannot be skipped.
            kaiwaApplyBaselineStyle();
            drawKaiwa_kotobaBattleWindow();
            kaiwaReapplyTheme();
        }

        // Always render update prompt overlay (mode-independent)
        drawKaiwa_appUpdatePrompt();

        // Capture status toast lifetime (#278)
        updateCaptureStatus();

        // After every window has drawn - and so reported where it is - the
        // focus tour decides what to light (spec 023). Native windows only;
        // it draws nothing into this ImGui frame.
        FocusTour::tick();

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
        {
            destroyOcrPopups();
            // Watch may have left the overlay one line tall (spec 022).
            // Idle is the one place every exit from Watch passes through.
            releaseWatchStrip();
            // Not while the update prompt or the up-to-date notice is up:
            // both are drawn above, mode-independent, and this reset used to
            // make them invisible in the same frame they had raised the
            // overlay - a startup update notification that nobody could see,
            // requesting focus every frame.
            if (!appUpdateUiActive() && glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
            {
                glfwSetWindowOpacity(overlayWindow, 0.0f);
            }
        }

        // Closed unconditionally: a frame opened and never rendered
        // strands ImGui mid-frame, and the next NewFrame walks a half-built
        // draw list. There is no path out of the loop body between the two.
        ImGui::Render();
        glClear(GL_COLOR_BUFFER_BIT);
        ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());

        glfwSwapBuffers(overlayWindow);

        // The capture popups live in a window of their own (spec 025):
        // their frame after this one, whatever mode the shell is in - the
        // card can be open beside them.
        KaiwaUI::Popups::frame();
    }

    LOG_DEBUG("Cleaning up...\n");

    // Destroy any remaining OCR popup windows before teardown.
    destroyOcrPopups();
    KaiwaUI::PopupHost::shutdown();

    // Stop background threads FIRST so they don't touch torn-down resources.
    stopHotkeyListener();
    SnippetProcessor::get().stop();
    // Before shutdown(), not after: it frees what they are still using.
    joinKotobaBackgroundWork();
    Kotoba::KotobaBattle::get().shutdown();
    // Cancels a download in flight and joins both updater workers. Before
    // GLFW goes: they post to its event loop, and a joinable thread left
    // for static teardown is std::terminate.
    shutdownAppUpdater();
    // Same hazard, same reason: the corpus download's worker outlives its
    // own completion until somebody joins it.
    shutdownPublishedCorpusFetch();
    // The tour's windows, and its last record lines and progress, before
    // the window system goes.
    FocusTour::shutdown();
#ifdef KAIWA_HAS_PADDLEOCR
    Kaiwa::OCR::OCRManager::get().stop();
#endif

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(overlayWindow);
    glfwTerminate();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    Shell_NotifyIconW(NIM_DELETE, &nid);
    LOG_DEBUG("Exiting...\n");
    return 0;
}