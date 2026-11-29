#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include <cstdint>
#include <stdio.h>
#include <atomic>
#include <thread>
#include <iostream>
#include <optional>
#include <mutex>
#include <utility>

#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include "rc.hh"
#include "screen_text/badge.hh"
#include "screen_text/lens.hh"
#include "screen_text/own_windows.hh"
#include "screen_text/session.hh"
#include "logger/log.hpp"
#include "kaiwalens.hh"
#include <curl/curl.h>
#include <nlohmann/json.hpp>
#include <fstream>
#include "kaiwa_snippet.hh"
#include "jtext/jtext_widget.hh"
#include "ocr_popups.hh"
#include "popup_host_window.hh"
#include "lookup_log.hh"
#include "known_words.hh"
#include "card_details.hh"
#include "ui_tasks.hh"
#include "watch_hearing.hh"
#include "watch_window.hh"
#include "nihongo/kanji_similarity.hh"
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/stemmer_base.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "dict_search.hh"
#include "speech.hh"
#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "welcome_window.hh"
#include "kaiwa_runtime.hh"

#include "settings/manager.hh"
#include <filesystem>
#include "dicts/published_corpus.hh"
#include "ui_text.hh"
#include "refusals.hh"
#include "capture_toast.hh"
#include "flashcard_save.hh"
#include "translation_worker.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#include "reading_strip_window.hh"
#endif

#include "app_fonts.hh"
#include "tour/tour_window.hh"
#include "metrics/profiler.hh"
#include "telemetry.hh"
#include "watch_tuning.hh"
#include "tray.hh"
#include "menu_window.hh"
#include "kaiwa/platform/crashdump.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/fatal.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/migration.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/desktop.hh"
#include "window_identity.hh"
#include "kaiwa/platform/clipboard.hh"
#include "kaiwa/platform/session_lock.hh"
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/instance.hh"
#include "kaiwa/platform/prompt.hh"
#include "kaiwa/platform/icon.hh"

namespace
{
/// The command a learner binds in the desktop's keyboard settings when the
/// desktop gives no shortcut: the installed program's name (the .deb's
/// /usr/bin/kaiwalens, as its desktop entry runs it), not the build's.
constexpr const char *kCaptureCommand = "kaiwalens --capture";

using json = nlohmann::json;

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

/// What Windows draws for us - the tray tooltip - worded again after a
/// language switch. ImGui's
/// windows look their text up every frame; these keep what they were given.
/// The tray menu is built when it opens, and balloons when shown.
void refreshNativeText()
{
    Kaiwa::Platform::Tray::setTooltip(KaiwaTray::tooltip());
}
} // namespace

void showTrayBalloon(const std::string &title, const std::string &text)
{
    RECORD_CALL();
    Kaiwa::Platform::Tray::notify(title, text);
}

namespace
{
/// What the system said since the last frame (spec 026: the platform's
/// events, where the Windows message loop used to act on them directly).
void handlePlatformEvent(const Kaiwa::Platform::Event &event)
{
    using namespace Kaiwa::Platform;
    if (const auto *hotkey = std::get_if<HotkeyPressed>(&event))
    {
        onHotkeyPressed(hotkey->id);
    }
    else if (const auto *tray = std::get_if<TrayCommand>(&event))
    {
        KaiwaTray::onCommand(tray->item);
    }
    else if (std::holds_alternative<ClipboardChanged>(event))
    {
        const std::string text = Clipboard::text();
        if (!text.empty())
        {
            SnippetProcessor::get().addSnippet(text);
        }
    }
    else if (std::holds_alternative<SessionLocked>(event))
    {
        onSessionLock(true); // Watch waits for the learner (spec 032 T020)
        Kaiwa::ScreenText::Session::get().onLock(true);
    }
    else if (std::holds_alternative<SessionUnlocked>(event))
    {
        onSessionLock(false);
        Kaiwa::ScreenText::Session::get().onLock(false);
    }
    else if (std::holds_alternative<QuitRequested>(event))
    {
        isAppRunning = false;
    }
    else if (const auto *changed = std::get_if<ServiceStateChanged>(&event))
    {
        // A desktop that answers later (the portals, spec 026 US4): what it
        // said, and the learner told when it said no to the shortcuts.
        LOG_INFO("Platform: {} changed state: {}\n", changed->service, changed->reason);
        // Unasked refusals are said once per run, in the learner's
        // language (spec 032 FR-009); the English detail is only logged.
        if (changed->state != ServiceState::Ready)
        {
            if (const auto said = KaiwaUI::Refusals::messageFor(changed->service, changed->reason, kCaptureCommand))
            {
                showTrayBalloon(said->title, said->body);
            }
        }
    }
    else if (const auto *command = std::get_if<InstanceCommand>(&event))
    {
        // A second start's request (contracts/command-channel.md), logged
        // with where it came from (constitution II).
        LOG_INFO("Command channel: {}\n", command->command);
        if (command->command == "capture")
        {
            onHotkeyPressed(HOTKEY_CAPTURE_SCREEN); // exactly as the hotkey
        }
        else if (command->command == "menu")
        {
            KaiwaMenu::open(false);
        }
        else if (command->command == "activate")
        {
            // Started again while running: the tour forward, when it is open
            // (spec 031 FR-024); otherwise the menu, where there is no tray
            // to find it in.
            if (Tour::Window::open())
            {
                Tour::Window::bringForward();
            }
            else if (Tray::state() != ServiceState::Ready)
            {
                KaiwaMenu::open(true);
            }
        }
        else if (command->command == "quit")
        {
            isAppRunning = false;
        }
    }
}
} // namespace

namespace
{

static void glfw_error_callback(int32_t error, const char *description)
{
    LOG_DEBUG("Glfw Error {}: {}\n", error, description);
}
} // namespace

// int WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
static int32_t runKaiwaLens(int32_t argc, char **argv)
{
    RECORD_CALL();
    // "Restart now" (update_window.cc) starts the new copy FIRST and lets
    // this one exit second, and says so on the command line.
    bool restarted = false;
    bool logSession = false;
    // The command line of contracts/command-channel.md (spec 026 T065): to
    // the running copy when there is one, else done by this one once started.
    bool wantCapture = false;
    bool wantMenu = false;
    bool wantQuit = false;
    for (int32_t i = 1; i < argc; ++i)
    {
        restarted = restarted || std::string_view(argv[i]) == "--restarted";
        logSession = logSession || std::string_view(argv[i]) == "--log-session";
        wantCapture = wantCapture || std::string_view(argv[i]) == "--capture";
        wantMenu = wantMenu || std::string_view(argv[i]) == "--menu";
        wantQuit = wantQuit || std::string_view(argv[i]) == "--quit";
        // Undo what an AppImage's first start put in the desktop's menus.
        if (std::string_view(argv[i]) == "--remove-desktop-entry")
        {
            const bool removed = Kaiwa::Platform::Desktop::remove(kKaiwaDesktopId);
            (void)std::fprintf(stderr, "%s\n", removed ? "Removed." : Kaiwa::Platform::Desktop::lastError().c_str());
            return removed ? 0 : 1;
        }
    }
    // What this system offers and which implementation each service uses,
    // on stderr, for bug reports (spec 026, contracts/command-channel.md).
    // Nothing else starts, so it works beside a running copy.
    if (logSession)
    {
        Kaiwa::Platform::printReport({"KaiwaLens", /*overlay=*/true});
        return 0;
    }

    // One KaiwaLens: a second would register the same hotkeys, add a second
    // tray icon and run its own OCR over the first's popups. The lock is
    // also the installer's handshake (the platform keeps the mutex name
    // kaiwa.iss waits on). A restart finds its predecessor still exiting,
    // and took it for another copy: it said "already running" and quit, so
    // "Restart now" after a dictionary download left no KaiwaLens at all
    // (owner's report, 2026-09-26). It waits for that copy to go instead;
    // 15 s [H]: the old copy has only its shutdown left to do.
    const bool alreadyRunning = !Kaiwa::Platform::Instance::acquire("KaiwaLens", restarted ? 15000 : 0);
    const int32_t restartWaitMs = Kaiwa::Platform::Instance::waitedMs();
    if (!alreadyRunning && wantQuit)
    {
        return 0; // nothing running to quit
    }
    if (alreadyRunning)
    {
        // A second start hands its request to the running copy over the
        // command channel (Linux). Where there is none (Windows) a plain
        // second start still gets the box below.
        const char *command = wantQuit ? "quit" : wantCapture ? "capture" : wantMenu ? "menu" : "activate";
        const std::string answer = Kaiwa::Platform::Instance::send("KaiwaLens", command);
        if (answer == "ok")
        {
            return 0;
        }
        if (wantQuit || wantCapture || wantMenu)
        {
            (void)std::fprintf(stderr, "KaiwaLens is running but %s\n",
                               answer.empty() ? "did not answer" : ("answered: " + answer).c_str());
            return 2;
        }
    }

    // Library init is explicit now — loading kaiwa_core no longer parses
    // config under the loader lock (#366). The block below then overrides
    // with this shell's own preferences, exactly as it always has.
    //
    // Where things live (spec 026 FR-011, spec 027 T006): every installed
    // copy names its folders - the known folders on Windows, the XDG ones on
    // Linux - before anything reads the settings; a build tree keeps
    // everything beside the executable and names nothing. Until 2026-09-27
    // KaiwaLens named nothing anywhere, and its first package wrote its log
    // and settings into whatever folder it was started from.
    Kaiwa::Platform::Locations::init("KaiwaLens");
    // A crash leaves its dump in the CrashDumps folder (spec 027 T016), in
    // either install mode; --test-crash proves it (quickstart §2).
    Kaiwa::Platform::CrashDump::install(Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::CrashDumps),
                                        "KaiwaLens", KAIWA_VERSION);
    for (int32_t i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--test-crash")
        {
            Kaiwa::Platform::CrashDump::crashNow();
        }
    }
    // Proves the last resort (the test book): an error thrown in a background
    // thread, which nothing catches, ends the program told and dumped.
    for (int32_t i = 1; i < argc; ++i)
    {
        if (std::string_view(argv[i]) == "--test-fatal")
        {
            std::thread([] { throw std::runtime_error("--test-fatal: a background task failed on purpose"); }).join();
        }
    }
    // An install from before spec 027 kept the learner's files beside the
    // program: they move now, before anything opens them (FR-008). Not by a
    // second copy, while the first has them open.
    const Kaiwa::Platform::Migration::Result moved =
        alreadyRunning ? Kaiwa::Platform::Migration::Result{} : Kaiwa::Platform::Migration::runAtStart("KaiwaLens");
    const auto folders = Kaiwa::Platform::Locations::coreFolders();
    KaiwaCoreConfig coreConfig;
    coreConfig.configPath = folders.configFile;
    coreConfig.appDir = folders.appDir;
    coreConfig.resourcesDir = folders.resourcesDir;
    coreConfig.modelsDir = folders.modelsDir;
    coreConfig.stateDir = folders.stateDir;
    // Files still in the old install folder are used there (FR-008).
    coreConfig.corpusPath = folders.corpusPath;
    coreConfig.userDataDir = folders.userDataDir;
    kaiwaCoreInit(coreConfig);

    // Honour the configured destination and verbosity. This is a windowed binary
    // with no console attached, so console output would go nowhere: log to file
    // unless the configuration explicitly asks otherwise.
    // A second copy leaves the log alone: it is the first one's.
    if (!alreadyRunning)
    {
        const auto &settings = Settings::SettingsManager::get();
        Log::get().configure(logTypeFromName(settings.getString("log_type", "file")),
                             Settings::getStatePath("log.txt"));
        Log::get().set_level(logSeverityFromName(settings.getString("log_level", "info")));
    }
    for (const auto &step : moved.steps) // FR-015, now that there is a log
    {
        LOG_INFO("{}\n", step);
    }
    // Told once, from the thread that owns the tray icon (below).
    bool moveNoteDue = moved.announce;
    bool movePendingDue = !moved.finished;
    bool oldCopyDue = !alreadyRunning && Kaiwa::Platform::Migration::takeOldCopyNotice("KaiwaLens");

    // The interface language (spec 024): the learner's choice, else Windows'
    // display language if KaiwaLens has it released, else English. Logged
    // with the reason, so a report of wrong text can be read against it.
    KaiwaUI::Text::init();
    if (restarted)
    {
        LOG_INFO("Restart: this copy was started to install downloaded dictionaries; the previous one {} after {} ms\n",
                 alreadyRunning ? "had not exited" : "was gone", restartWaitMs);
    }

    if (alreadyRunning)
    {
        // Said in a box rather than silently: the user double-clicked and
        // saw nothing happen.
        Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("common.app_name"), KaiwaUI::Text::tr("common.already_running"),
                                      Kaiwa::Platform::Prompt::Kind::Information);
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
        else if (installed.attempted)
        {
            // KaiwaLens restarted for them: said once it is up.
            noteDictionariesInstalled();
        }
    }

    // The platform boundary (spec 026): the hidden window the tray, the
    // clipboard and session changes report to, and the message pump.
    if (const auto started = Kaiwa::Platform::init({"KaiwaLens", /*overlay=*/true}); !started)
    {
        // A refusal the platform names by code is said in the learner's
        // language, title, what is wrong and what to do (spec 032 T012);
        // anything else is the generic message, as before.
        LOG_DEBUG("Platform start refused: {} ({})\n", started.code.empty() ? "no code" : started.code, started.detail);
        if (const auto said = KaiwaUI::Refusals::startupMessage(started.code))
        {
            Kaiwa::Platform::Prompt::tell(said->title, said->body, Kaiwa::Platform::Prompt::Kind::Error);
        }
        else
        {
            Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("common.error"), KaiwaUI::Text::tr("common.window_failed"),
                                          Kaiwa::Platform::Prompt::Kind::Error);
        }
        return 0;
    }
#if defined(KAIWA_TELEMETRY)
    KaiwaUI::Telemetry::start(); // Debug builds: telemetry.csv beside log.txt
#endif
    // The command channel: a second start's --capture, --menu, --quit.
    Kaiwa::Platform::Instance::listen();
    // An AppImage puts itself in the desktop's menus (FR-019); elsewhere
    // the installer or the package did. Not again once the learner took it
    // out (the tray's "Remove from the applications menu").
    if (Settings::SettingsManager::get().getBool("linux.desktop_entry", true))
    {
        using Kaiwa::Platform::Desktop::Result;
        // In the learner's interface language: the language KaiwaLens
        // speaks to them in.
        const auto result = Kaiwa::Platform::Desktop::ensure({kKaiwaDesktopId,
                                                              KaiwaUI::Text::tr("common.app_name"),
                                                              KaiwaUI::Text::tr("common.desktop_generic_name"),
                                                              KaiwaUI::Text::tr("common.desktop_comment"),
                                                              {"Education", "Languages"}});
        if (result == Result::Written || result == Result::Updated)
        {
            LOG_INFO("Desktop entry {}\n", result == Result::Written ? "written" : "updated for this file");
        }
        else if (result == Result::Failed || !Kaiwa::Platform::Desktop::lastError().empty())
        {
            LOG_INFO("Desktop entry: {}\n", Kaiwa::Platform::Desktop::lastError());
        }
    }

    // Logged, not fatal: a refused registration used to end the process
    // here, although the notification is only ever logged.
    Kaiwa::Platform::SessionLock::watch();
    Kaiwa::Platform::Clipboard::watch(true);

    LOG_INFO("=== KaiwaLens Hotkeys ===\n");
    startHotkeys(); // logs each registration

    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit())
    {
        return 1;
    }

    overlayWindow = captureOverlayInit();

    Kaiwa::Platform::Icon::apply(overlayWindow);
    // Registered WITH the version already in it: the icon exists for a
    // while before OCR reports in, and hovering during that window used to
    // show a bare name. The menu is built each time it opens.
    // No tray on this desktop (Fedora's GNOME as installed): the same menu
    // in a window, and a word about why, once (spec 026 T064).
    if (!Kaiwa::Platform::Tray::show(KaiwaTray::tooltip(), KaiwaTray::buildMenu))
    {
        KaiwaMenu::open(/*becauseNoTray=*/true);
    }
    else if (wantMenu)
    {
        KaiwaMenu::open(false);
    }
    bool captureOnStart = wantCapture;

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
    // dark over what is now a light application.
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
    // The bundled fonts through FreeType, with the fallback merged and the
    // Japanese font's own vertical glyphs reachable (app_fonts.hh).
    KaiwaUI::Fonts::addBundled(io.Fonts, 21.0f, JText::installVerticalFont);
    // Every size at 2x; the screens push 0.5 for body copy
    // (kaiwaPushFontScale). This was ImFont::Scale, obsolete since 1.92.
    ImGui::GetStyle().FontScaleMain = 2.0f;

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
                // Nor while Watch is on behind a card or Settings: its
                // result is Watch's, not a capture's popups.
                KaiwaUI::Tasks::post(
                    []
                    {
                        const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
                        if (Kaiwa::OCR::OCRManager::get().hasResult() &&
                            (mode == KaiwaMode::Idle || mode == KaiwaMode::OCR_result) &&
                            !kaiwaWatchOn.load(std::memory_order_relaxed))
                        {
                            kaiwaCurrentMode.store(KaiwaMode::OCR_result, std::memory_order_relaxed);
                        }
                    });
            });
        // Tokenize on the worker thread so the render thread only has to create the
        // popup windows when the result lands.
        ocrMgr.setResultPostProcessor(
            [](Kaiwa::OCR::OCREngineResult &result)
            {
                for (auto &item : result.items)
                {
                    item.display_text = tokenizeForDisplay(item.text);
                    item.constructions = constructionsForDisplay(item.text);
                }
            });
        ocrMgr.start(sm);
        LOG_INFO("OCR engine: {} (loading in background)\n", ocrMgr.engineName());
    }
#endif
    // Pre-initialize SnippetProcessor so first OCR click doesn't stall.
    // Its worker makes each card's details with the card: the card's frame
    // only reads them (card_details.hh).
    SnippetProcessor::get().setDetailsBuilder(buildCardDetails);
    // The learner's word list, read in the background now rather than in
    // the first card's frame.
    primeWordInfoWindow();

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
    // Nothing waits for it - a hover arriving mid-warm-up simply queues behind
    // the same Lua lock it would have taken anyway - except the exit, which
    // joins it before the library closes. Detached, a fast exit could run
    // kaiwaCoreShutdown() under it (sweep 2026-09-30, F12).
    // A jthread, so an exception unwinding past it joins rather than
    // terminates (Fatal::guard reports it as it always has).
    std::jthread warmUp(
        []
        {
            try
            {
                const auto started = std::chrono::steady_clock::now();
                // The corpus read once into the cache, here, off the screen's
                // way; every WordAnalyzer did it before (spec 038).
                Search::DictSearch::sharedInstance()->preload();
                Grammar::ConstructionFinder().find("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xa6"); // 食べて
                Grammar::WordAnalyzer().analyze("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");    // 食べる
                Notes::LookupLog().stats("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b");
                // The card's first frame read these on the UI thread: the
                // known words (190 ms) and the look-alike pool (2026-10-06).
                (void)Notes::KnownWords::shared().size();
                (void)Nihongo::LookAlikes::shared().ensureLoaded(Settings::getMainDatabasePath());
                // A line as words (Segmenter): builds the UniDic lattice's
                // in-memory index, about 0.8 s, before the first capture. Not
                // one word, so the scan asks for its boundaries.
                (void)Grammar::scanSegments(
                    "\xe6\x97\xa5\xe6\x9c\xac\xe8\xaa\x9e\xe3\x82\x92\xe8\xaa\xad\xe3\x82\x80"); // 日本語を読む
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
        });

    // Check for application updates in the background.
    startBackgroundUpdateCheck();
    // And for newer dictionaries: an install never hears of them otherwise
    // (2026-10-02).
    startCorpusOfferCheck();

    // What this launch has earned: the tour on a copy nobody has used, the
    // release notes after an update, nothing at all the rest of the time.
    // Decided once, here, after the settings are loaded.
    KaiwaUI::Welcome::armAtStartup();

    Kaiwa::Platform::Overlay::hide(overlayWindow);

    // MAIN LOOP
    LOG_DEBUG("Entering main loop...\n");
    // A floor under each frame: 90% of the display's refresh interval. Vsync
    // paces the loop while the overlay is on screen, and a paced frame
    // already takes a whole interval, so this never waits then. It waits
    // when nothing paces it: macOS returns from a swap at once for a window
    // that is hidden or covered, and KaiwaLens's overlay is hidden whenever
    // it is idle there - the loop ran 650 frames a second and kept a core
    // busy doing nothing (2026-09-30).
    GLFWmonitor *paceMonitor = glfwGetPrimaryMonitor();
    const GLFWvidmode *paceMode = paceMonitor != nullptr ? glfwGetVideoMode(paceMonitor) : nullptr;
    const auto frameFloor = std::chrono::microseconds(
        900000 / (paceMode != nullptr && paceMode->refreshRate > 0 ? paceMode->refreshRate : 60));
    auto frameStarted = std::chrono::steady_clock::now();
    // Escape for a word card that does not have the keyboard, watched on a
    // thread of its own: a frame with Hear's window in it takes tens of
    // milliseconds, and a tap on the key shorter than that fell between two
    // reads of it (owner, 2026-10-15). Each press while a card is open is
    // kept until the loop takes it.
    std::atomic<bool> escapePressed{false};
    std::atomic<bool> escapeWatching{true};
    std::mutex cardClickMutex;
    std::optional<std::pair<int32_t, int32_t>> cardClick;
    std::thread escapeWatcher(
        [&]
        {
            bool wasDown = true; // a key already held when the card opened is not a press
            bool wasOther = true;
            bool wasButtonDown = true;
            // When a word card was last up. The Escape that closes a card is the
            // card's: the card is gone the instant the key goes down (the hotkey
            // answers at once), a few milliseconds before this thread sees the
            // key, and it must not count as an Escape for the subtitles or the
            // readings behind it.
            auto lastCard = std::chrono::steady_clock::time_point{};
            while (escapeWatching.load(std::memory_order_relaxed))
            {
                const bool down = Kaiwa::Platform::Display::escapeDown();
                const bool other = Kaiwa::Platform::Display::otherInputDown();
                const bool buttonDown = Kaiwa::Platform::Display::primaryButtonDown();
                const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
                {
                    const std::lock_guard<std::mutex> lock(cardClickMutex);
                    if (mode != KaiwaMode::Lookup)
                    {
                        cardClick.reset();
                    }
                    else if (buttonDown && !wasButtonDown)
                    {
                        // Save the position at the press: by the next frame
                        // the pointer can already be back over the card.
                        cardClick = Kaiwa::Platform::Display::pointer();
                    }
                }
                wasButtonDown = buttonDown;
                const auto polled = std::chrono::steady_clock::now();
                if (mode == KaiwaMode::Lookup)
                {
                    lastCard = polled;
                }
                const bool cardJustWas = polled - lastCard < std::chrono::milliseconds(400);
                if (mode != KaiwaMode::Lookup)
                {
                    escapePressed.store(false, std::memory_order_relaxed);
                }
                else if (down && !wasDown)
                {
                    escapePressed.store(true, std::memory_order_relaxed);
                }
                // Hear's subtitles: Escape clears them (with a card open, the
                // card takes the press), any other key or a click keeps them.
                if (kaiwaHearSession.load(std::memory_order_relaxed))
                {
                    if (down && !wasDown && !cardJustWas)
                    {
                        noteHearEscape();
                    }
                    if (other && !wasOther)
                    {
                        noteHearInput();
                    }
                }
                else if (kaiwaWatchOn.load(std::memory_order_relaxed) && mode == KaiwaMode::Watch && down && !wasDown &&
                         !cardJustWas)
                {
                    noteWatchEscape();
                }
                wasDown = down;
                wasOther = other;
                std::this_thread::sleep_for(std::chrono::milliseconds(5));
            }
        });
    std::uint32_t nativeTextGeneration = KaiwaUI::Text::generation();
    while (isAppRunning)
    {
        Kaiwa::ScreenText::OwnWindows::update(); // spec 067 R6: the cache never reads KaiwaLens itself
#ifdef KAIWA_HAS_PADDLEOCR
        followScreenTextUnderCapture(); // spec 067 FR-022: open word boxes follow the screen
#endif
        Kaiwa::ScreenText::Badge::update(); // spec 067 FR-013: the learner can see it is on
        Kaiwa::ScreenText::Lens::update();  // spec 068: the lens while its key is held
        // `kaiwa_app --capture` with nothing running: this copy started, and
        // captures as the hotkey would once it is idle.
        if (captureOnStart && kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
        {
            captureOnStart = false;
            LOG_INFO("Capture asked for on the command line\n");
            onHotkeyPressed(HOTKEY_CAPTURE_SCREEN);
        }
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
            // Answers the learner's own binding, so said each time; with
            // what to do about it (spec 032 T003).
            body += '\n';
            body += KaiwaUI::Text::tr("tray.hotkey_unavailable.do");
            showTrayBalloon(KaiwaUI::Text::tr("tray.hotkey_unavailable.title"), body);
        }

        // The move out of the old install folder (spec 027 FR-009): said
        // once when it is done, and while something is left, each start.
        if (moveNoteDue)
        {
            moveNoteDue = false;
            showTrayBalloon(KaiwaUI::Text::tr("tray.migration.done.title"),
                            KaiwaUI::Text::tr("tray.migration.done.body"));
        }
        else if (movePendingDue)
        {
            movePendingDue = false;
            showTrayBalloon(
                KaiwaUI::Text::tr("tray.migration.pending.title"),
                KaiwaUI::Text::fill("tray.migration.pending.body", {{"count", std::to_string(moved.pending)}}));
        }
        else if (oldCopyDue)
        {
            // One balloon at a time: the next pass says this one.
            oldCopyDue = false;
            showTrayBalloon(KaiwaUI::Text::tr("tray.migration.old_copy.title"),
                            KaiwaUI::Text::tr("tray.migration.old_copy.body"));
        }
        else if (takeFailedInstallNote())
        {
            // The last update did not finish (spec 017 T016).
            showTrayBalloon(KaiwaUI::Text::tr("tray.update_failed.title"),
                            KaiwaUI::Text::fill("tray.update_failed.body", {{"version", KAIWA_VERSION}}));
        }
        else if (takeCorpusOfferNote())
        {
            // Dictionaries this version cannot use (spec 038), or newer ones
            // published: a window of its own with the download, not a balloon
            // that fades and a line in Settings nobody opens (owner,
            // 2026-10-04).
            showDictionariesPrompt();
        }

        // A downloaded corpus goes in at once (owner, 2026-10-04): KaiwaLens
        // restarts to install it, as soon as the learner is not in the
        // middle of something.
        installDownloadedDictionaries();

        // A language switch in Settings: ImGui's windows follow on their
        // next frame, and what Windows draws for us is worded again here.
        if (const std::uint32_t textGeneration = KaiwaUI::Text::generation(); textGeneration != nativeTextGeneration)
        {
            nativeTextGeneration = textGeneration;
            refreshNativeText();
        }

        Kaiwa::Platform::pump();
        for (Kaiwa::Platform::Event event; Kaiwa::Platform::nextEvent(event);)
        {
            handlePlatformEvent(event);
        }
        if (!isAppRunning)
        {
            break;
        }

        glfwPollEvents();
        // What the background answered since the last frame, applied before
        // anything is drawn from it (ui_tasks.hh).
        KaiwaUI::Tasks::drain();
        // Before anything that acts on Idle: an Escape or a closed window
        // while watching is not Idle (kaiwaWatchOn).
        holdWatch();

        // First run: no usable corpus yet. Raise setup from Idle rather than
        // letting the user meet an overlay that silently finds nothing (#311).
        // Only from Idle, so it never steals a capture or a lookup in progress.
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && firstRunSetupNeeded())
        {
            kaiwaCurrentMode.store(KaiwaMode::FirstRun, std::memory_order_relaxed);
        }
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && KaiwaUI::Welcome::active())
        {
            kaiwaCurrentMode.store(KaiwaMode::Welcome, std::memory_order_relaxed);
        }
        // Setup answered (the download may still be running: the tour needs
        // no dictionary) and nothing else wants the screen: a newcomer's tour
        // opens here (spec 031 FR-015). Decided once per session inside.
        else if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle && !Tour::Window::open())
        {
            Tour::Window::maybeAutoStart();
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
        holdWatch();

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
        // The cursor is this window's to set only while it is on screen and
        // takes clicks. On macOS a hidden or click-through overlay still
        // covers the screen, and its arrow every frame fought the tour's and
        // the popups' hand (2026-09-30).
        {
            ImGuiIO &cursorIo = ImGui::GetIO();
            const bool ownsCursor = glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE &&
                                    glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_FALSE &&
                                    glfwGetWindowOpacity(overlayWindow) > 0.0f;
            if (ownsCursor)
            {
                cursorIo.ConfigFlags &= ~ImGuiConfigFlags_NoMouseCursorChange;
            }
            else
            {
                cursorIo.ConfigFlags |= ImGuiConfigFlags_NoMouseCursorChange;
            }
        }
        ImGui_ImplGlfw_NewFrame();
        ImGui::NewFrame();

        {
            const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
            if (mode != KaiwaMode::Watch && !(mode == KaiwaMode::Lookup && watchReadingsStayBehindCard()))
            {
                hideWatchReadingOverlay();
            }
            static bool wasSelecting = false;
            const bool selecting = mode == KaiwaMode::OCR || mode == KaiwaMode::WatchSelect;
            if (wasSelecting && !selecting)
            {
                selection_started = false;
                requestDismissHotkey(false);
                if (mode != KaiwaMode::Watch)
                {
                    Kaiwa::Platform::Overlay::setNoActivate(overlayWindow, false);
                }
            }
            if (selecting != wasSelecting)
            {
                // The selection overlay covers the screen: the screen text
                // cache must neither read it nor re-read the page after it.
                Kaiwa::ScreenText::Session::get().holdFrames(selecting);
            }
            wasSelecting = selecting;
            if (selecting)
            {
                drawOCR_UI(); // same rubber-band selection for one-shot and watch
            }
        }

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::OCR_result)
        {
            drawOCR_Results();
        }

        // Hear's text has a window of its own and stays up with a word card open.
        // It shares the strip renderer's line buffer with Watch, so preserve
        // Watch's fully annotated line while Hear composes its transcript.
#ifdef KAIWA_HAS_PADDLEOCR
        std::optional<KaiwaUI::Strip::Line> watchLine;
        if (kaiwaHearSession.load(std::memory_order_relaxed) && kaiwaWatchOn.load(std::memory_order_relaxed))
        {
            watchLine = KaiwaUI::Strip::currentLine();
        }
#endif
        if (kaiwaHearSession.load(std::memory_order_relaxed))
        {
            drawKaiwa_hearWindow();
        }
#ifdef KAIWA_HAS_PADDLEOCR
        if (watchLine)
        {
            KaiwaUI::Strip::setLine(std::move(*watchLine));
        }
#endif

        // Draw Watch after Hear. They share the strip's measurement/token
        // buffer, but each owns a separate native window. Rendering Hear
        // first lets Watch restore its own line (including furigana) without
        // changing the already-presented Hear window.
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Watch ||
            (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup && watchReadingsStayBehindCard()))
        {
            drawKaiwa_watchWindow();
        }

        {
            static bool cardEscapeHeld = false;
            const bool lookup = kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup;
            if (lookup != cardEscapeHeld)
            {
                cardEscapeHeld = lookup;
                requestCardDismissHotkey(lookup);
            }
        }

        // Keep this outside the Lookup branch so a card dismissal clears the
        // focus history before the next card can open.  Otherwise a card
        // closed by clicking away leaves this latched and immediately closes
        // the following card as well.
        static bool externalCardWasFocused = false;
        std::optional<std::pair<int32_t, int32_t>> click;
        {
            const std::lock_guard<std::mutex> lock(cardClickMutex);
            click.swap(cardClick);
        }
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
        {
            // A word card opened by the pointer (from the subtitles of Hear or
            // Watch, or a popup) is opened while another program has the
            // keyboard, so Escape never reaches the card's window: it is read
            // from the keyboard itself, once per press, and only while the
            // window does not have the key (when it does, its own callback
            // handles it).
            // The system's answer, not GLFW's: on Windows GLFW_FOCUSED is the
            // thread's active window, true for a card shown without activation
            // (one opened by hovering, spec 068) while the page has the key.
            const bool windowHasKey = Kaiwa::Platform::Overlay::isForeground(overlayWindow);
            // Cards opened over another application do not receive an ImGui
            // click when the learner clicks outside them; focus simply moves
            // back to the application underneath. Treat that focus loss as
            // outside-click dismissal for Watch, Hear, and Auto Text Tracking.
            const bool externalCard = kaiwaWatchOn.load(std::memory_order_relaxed) ||
                                      kaiwaHearSession.load(std::memory_order_relaxed) ||
                                      Kaiwa::ScreenText::Session::get().on();
            const bool closedByClick =
                externalCard && click && closeWordInfoOnOutsideClick(click->first, click->second);
            if (closedByClick || !externalCard)
            {
                externalCardWasFocused = false;
            }
            else if (windowHasKey)
            {
                externalCardWasFocused = true;
            }
            else if (externalCardWasFocused)
            {
                LOG_DEBUG("External-mode word card lost focus: dismissing outside click\n");
                dismissWithEscape();
            }
            const bool escapeDown = escapePressed.exchange(false, std::memory_order_relaxed) && !windowHasKey;
            if (escapeDown && kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
            {
                LOG_DEBUG("Escape read from the keyboard: the word card does not have the key\n");
                dismissWithEscape();
            }
            if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
            {
                drawKaiwa_wordInfoWindow();
            }
        }
        else
        {
            externalCardWasFocused = false;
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

        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Menu)
        {
            KaiwaMenu::draw();
        }

        // The tour holds the main window while it is open (spec 031 TD-1).
        // Any other screen asked for in the meantime - Settings or the
        // dictionary from the tray, What's New - leaves it first, its place
        // kept, and then opens (FR-024). Its own Leave has closed it already.
        if (Tour::Window::open() && kaiwaCurrentMode.load(std::memory_order_relaxed) != KaiwaMode::Tour)
        {
            Tour::Window::leave("other_screen");
        }
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Tour)
        {
            Tour::Window::draw();
        }

        // Always render update prompt overlay (mode-independent)
        drawKaiwa_appUpdatePrompt();

        // Capture status toast lifetime (#278)
        updateCaptureStatus();

        // A window that closed during this frame returns to Watch before the
        // Idle clean-up below can take down the strip and its popups.
        holdWatch();
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Idle)
        {
            destroyOcrPopups();
            // Watch may have left the overlay one line tall (spec 022).
            // Idle is the one place every exit from Watch passes through.
            releaseWatchStrip();
            KaiwaUI::WatchHearing::end(); // hearing goes with Hear (specs 065, 066)
            releaseHear();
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

        KaiwaUI::WatchTuning::frame();
        finishWatchScreenshot();
        glfwSwapBuffers(overlayWindow);
        if (const auto due = frameStarted + frameFloor; std::chrono::steady_clock::now() < due)
        {
            std::this_thread::sleep_until(due);
        }
        frameStarted = std::chrono::steady_clock::now();

        // The capture popups live in a window of their own (spec 025):
        // their frame after this one, whatever mode the shell is in - the
        // card can be open beside them.
        KaiwaUI::Popups::frame();
        // So does the capture toast (spec 026 T081), drawing only while shown.
        CaptureToast::frame();
        Kaiwa::ScreenText::Badge::frame();
        Kaiwa::ScreenText::Lens::frame();
    }

    escapeWatching.store(false, std::memory_order_relaxed);
    escapeWatcher.join();

    LOG_DEBUG("Cleaning up...\n");

    // The screen text mode has a reading thread and a poll thread, and a
    // joinable thread left for static teardown is std::terminate (as with the
    // updaters below). Joined first: its lookups reach the popups, and its
    // reads reach the OCR manager, both still up here.
    Kaiwa::ScreenText::Session::get().stop();

    // Destroy any remaining OCR popup windows before teardown.
    destroyOcrPopups();
    releaseWatchStrip();
    KaiwaUI::WatchHearing::shutdown();
    shutdownHear();
    KaiwaUI::PopupHost::shutdown();
    CaptureToast::shutdown();
    Kaiwa::ScreenText::Badge::shutdown();
    Kaiwa::ScreenText::Lens::shutdown();

    // Stop background threads FIRST so they don't touch torn-down resources.
    stopHotkeyListener();
    // The three that read the dictionaries and the library: joined while
    // both are still open (sweep 2026-09-30, F12).
    if (warmUp.joinable())
    {
        warmUp.join();
    }
    KaiwaUI::Translation::shutdown();
    KaiwaUI::Flashcards::shutdown();
    SnippetProcessor::get().stop();
    // Cancels a download in flight and joins both updater workers. Before
    // GLFW goes: they post to its event loop, and a joinable thread left
    // for static teardown is std::terminate.
    shutdownAppUpdater();
    // Same hazard, same reason: the corpus download's worker outlives its
    // own completion until somebody joins it.
    shutdownPublishedCorpusFetch();
    // The tour's last record line and progress, before the settings go.
    Tour::Window::leave("quit");
    // After everything that may still hand it work - the tour's last line,
    // a settings save - and while the dictionaries are open: it finishes
    // what was asked, then joins.
    // The screen reads have a thread of their own (a portal grab can wait
    // minutes on its dialog); joined before what it reads goes away.
    KaiwaUI::WatchTuning::shutdown();
    KaiwaUI::ScreenReads::shutdown();
    KaiwaUI::Tasks::shutdown();
#ifdef KAIWA_HAS_PADDLEOCR
    Kaiwa::OCR::OCRManager::get().stop();
#endif

    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
    glfwDestroyWindow(overlayWindow);
    glfwTerminate();
    Kaiwa::Platform::shutdown();
#if defined(KAIWA_TELEMETRY)
    KaiwaUI::Telemetry::stop(); // its peaks go in the log, which still works here
#endif
    LOG_DEBUG("Exiting...\n");
    // While logging still works: after main() the atexit safety net logs
    // nothing (kaiwa_runtime.cc, afterMain).
    kaiwaCoreShutdown();
    return 0;
}

int main(int32_t argc, char **argv)
{
    RECORD_CALL();
    // An error nothing else handles - here or in any thread - ends KaiwaLens
    // told, logged and dumped, never as a bare crash (Kaiwa::Platform::Fatal).
    Kaiwa::Platform::Fatal::install(
        [](const std::string &detail)
        {
            const std::string logs = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State).string();
            Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("common.error"),
                                          KaiwaUI::Text::fill("common.fatal", {{"detail", detail}, {"folder", logs}}),
                                          Kaiwa::Platform::Prompt::Kind::Error);
        },
        [] { Kaiwa::Platform::CrashDump::writeNow(); });
    return Kaiwa::Platform::Fatal::guard([&] { return runKaiwaLens(argc, argv); });
}
