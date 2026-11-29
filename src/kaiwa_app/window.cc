#include "kaiwa_app.hh"
#include "ui_text.hh"
#include "screen_text/session.hh"

#include <cstdint>
#include <algorithm>
#include <thread>
#include <chrono>
#include <fstream>
#include <iostream>
#include "rc.hh"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/platform.hh"
#include "window_identity.hh"
#include "glad/glad.h"
#include "kaiwa_snippet.hh"
#include "ocr/ocr_engine.hh"
#include <nlohmann/json.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "ui_tasks.hh"
#include "watch_window.hh"
#include "watch_hearing.hh"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#include "ocr/image_utils.hh"
#endif

bool selection_started = false;
bool popup_moving = false;
double initial_x = 0;
double initial_y = 0;
double current_x = 0;
double current_y = 0;

std::atomic<bool> isAppRunning(true);
GLFWwindow *overlayWindow;
std::atomic<KaiwaMode> kaiwaCurrentMode(KaiwaMode::Idle);
std::atomic<KaiwaMode> kaiwaLookupReturnMode(KaiwaMode::OCR_result);
std::atomic<bool> kaiwaWatchOn(false);
std::atomic<bool> kaiwaPickWord(false);
std::atomic<bool> kaiwaCardWithoutFocus(false);
std::atomic<bool> kaiwaHearSession(false);
std::atomic<bool> kaiwaHearSelecting(false);

void overlayWindowFocusCb(GLFWwindow * /*window*/, int32_t /*focused*/)
{
    RECORD_CALL();
    // Nothing to do either way: the overlay keeps focus where it is.
}

namespace
{
// Where the last pointer event put the pointer. GLFW reports a button
// without its position, and glfwGetCursorPos answers with where the pointer
// is by the time the event is handled: a quick drag started at its middle
// (seen on X11, spec 026 US3). Events arrive in order, so this is where the
// press happened. Kept only while a capture is under way: the window is the
// card or Settings otherwise, and its positions are in their geometry.
// Unknown until the pointer moves over the overlay - and then it has not
// moved, so asking is right.
bool g_pointerKnown = false;
double g_pointerX = 0;
double g_pointerY = 0;

void pointerAtEvent(GLFWwindow *window, double *x, double *y)
{
    if (g_pointerKnown)
    {
        *x = g_pointerX;
        *y = g_pointerY;
        return;
    }
    glfwGetCursorPos(window, x, y);
}

#ifdef KAIWA_HAS_PADDLEOCR
/// Read the selection off the screen and hand it to the OCR worker. The
/// read is on the screen-reading thread (watch_window.hh): a grab and its
/// conversion are not the frame's work, and a portal's first grab waits on
/// its dialog for as long as the learner takes (owner, 2026-10-06). The
/// overlay is hidden before this is asked.
void readSelection(double x, double y, double w, double h)
{
    // On Windows the overlay is a layered window, which BitBlt leaves out
    // of the picture. On Linux it is an ordinary window and would be read
    // with the screen - OCR saw only the overlay. Hidden first, with a
    // moment for what was under it to be drawn again [H] (spec 026 US3) -
    // waited on the reading thread now, and the frames go on meanwhile.
    // macOS leaves KaiwaLens's own windows out of the picture (spec 028
    // R7), so nothing is waited for there.
    const bool redrawFirst = Kaiwa::Platform::session().system == Kaiwa::Platform::System::Linux;
    const Kaiwa::Platform::Rect area{static_cast<int32_t>(x), static_cast<int32_t>(y), static_cast<int32_t>(w),
                                     static_cast<int32_t>(h)};
    // With the screen text cache on and every part of the selection known,
    // the answer is already there: no grab, no read (spec 067 D3).
    if (auto known = Kaiwa::ScreenText::Session::get().answerCapture(area))
    {
        submitCachedCapture(std::move(*known), x, y, w, h);
        return;
    }
    KaiwaUI::ScreenReads::run(
        [redrawFirst, area, x, y, w, h]
        {
            if (redrawFirst)
            {
                std::this_thread::sleep_for(std::chrono::milliseconds(120));
            }
            // The platform reads the screen (spec 026 T015); an empty capture
            // is an error it has logged, never a black image.
            const Kaiwa::Platform::Image capture = Kaiwa::Platform::ScreenCapture::grab(area);
            if (capture.empty())
            {
                const bool refused = Kaiwa::Platform::ScreenCapture::state() == Kaiwa::Platform::ServiceState::Refused;
                const std::string why = Kaiwa::Platform::ScreenCapture::lastError();
                // The system said no, or could not: said where the selection
                // was, not only in the log (spec 026 FR-007, US4).
                KaiwaUI::Tasks::post([x, y, refused, why] { showCaptureFailed(x, y, refused, why); });
                return;
            }
            Kaiwa::OCR::Raster::Image image = Kaiwa::OCR::captureToImage(capture);
            if (image.empty())
            {
                return;
            }
            KaiwaUI::Tasks::post(
                [image = std::move(image), x, y, w, h]() mutable
                {
                    // A new selection or a watch begun while this one was
                    // read: its result would land in the middle of that one.
                    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
                    if (mode == KaiwaMode::OCR || mode == KaiwaMode::WatchSelect || mode == KaiwaMode::Watch)
                    {
                        LOG_DEBUG("Capture dropped: another began while it was read\n");
                        return;
                    }
                    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
                    // Give the capture a visible sign of life (#278) - the
                    // overlay is already hidden, so its own indicator is
                    // never seen.
                    noteCaptureSubmitted(x, y, ocrMgr.isReady());
                    ocrMgr.submitCapture(std::move(image), x, y, w, h);
                });
        });
}
#endif
} // namespace

void captureOverlayCursorPositionCb(GLFWwindow * /*window*/, double x, double y)
{
    RECORD_CALL();
    const KaiwaMode mode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    g_pointerKnown = mode == KaiwaMode::OCR || mode == KaiwaMode::WatchSelect;
    g_pointerX = x;
    g_pointerY = y;
    if (selection_started)
    {
        current_x = x;
        current_y = y;
    }
}

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y)
{
    RECORD_CALL();
    double relativeCursorX = 0.0;
    double relativeCursorY = 0.0;
    glfwGetCursorPos(window, &relativeCursorX, &relativeCursorY);
    int32_t windowTopLeftX = 0;
    int32_t windowTopLeftY = 0;
    glfwGetWindowPos(window, &windowTopLeftX, &windowTopLeftY);
    *x = windowTopLeftX + static_cast<int32_t>(std::floor(relativeCursorX));
    *y = windowTopLeftY + static_cast<int32_t>(std::floor(relativeCursorY));
}

GLFWmonitor *getMonitorAtCursor()
{
    RECORD_CALL();
    return Kaiwa::Platform::Display::monitorAtPointer();
}

OverlayBounds overlayBounds()
{
    RECORD_CALL();
    if (Kaiwa::Platform::session().session == Kaiwa::Platform::SessionType::Wayland)
    {
        // Through XWayland the pointer is seen only over an X window, and a
        // capture starts before there is one: the overlay covers every
        // monitor, and the selection says which one was meant.
        int32_t count = 0;
        GLFWmonitor **monitors = glfwGetMonitors(&count);
        OverlayBounds bounds;
        int32_t right = 0;
        int32_t bottom = 0;
        bool any = false;
        for (int32_t i = 0; i < count; ++i)
        {
            const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]);
            if (mode == nullptr)
            {
                continue;
            }
            int32_t mx = 0, my = 0;
            glfwGetMonitorPos(monitors[i], &mx, &my);
            if (!any)
            {
                bounds.x = mx;
                bounds.y = my;
                right = mx + mode->width;
                bottom = my + mode->height;
                any = true;
                continue;
            }
            bounds.x = (std::min)(bounds.x, mx);
            bounds.y = (std::min)(bounds.y, my);
            right = (std::max)(right, mx + mode->width);
            bottom = (std::max)(bottom, my + mode->height);
        }
        if (any)
        {
            bounds.width = right - bounds.x;
            bounds.height = bottom - bounds.y;
            return bounds;
        }
    }
    GLFWmonitor *monitor = getMonitorAtCursor();
    const GLFWvidmode *mode = monitor != nullptr ? glfwGetVideoMode(monitor) : nullptr;
    if (mode == nullptr)
    {
        // GLFW sees no display: a stalled window server on macOS gave no
        // monitor at all, and glfwGetVideoMode(NULL) crashed the start
        // (2026-09-29). A size to start with; the overlay is placed again
        // at each capture.
        LOG_WARN("Overlay: no monitor to size the overlay by; starting at 1280x720\n");
        return {0, 0, 1280, 720};
    }
    int32_t mx = 0, my = 0;
    glfwGetMonitorPos(monitor, &mx, &my);
    return {mx, my, mode->width, mode->height};
}

void centerWindowOnCursorMonitor(GLFWwindow *window, int32_t winW, int32_t winH)
{
    RECORD_CALL();
    GLFWmonitor *monitor = getMonitorAtCursor();

    // The WORK area, not the video mode: the mode includes the space the
    // taskbar occupies, so a window sized near the screen height was
    // centred with its bottom edge underneath it. Whatever sits there is
    // unreachable, and on the setup screen that was the Download button.
    //
    // A requested size larger than the work area is clamped rather than
    // honoured. Every caller's number is a preference chosen on somebody's
    // desktop, and a 1366x768 laptop has less room than any of them assume.
    int32_t wax = 0, way = 0, waw = 0, wah = 0;
    if (monitor == nullptr)
    {
        // No display GLFW can see: a sleeping one on macOS is left out, and
        // a start then (a login item, `--capture`) crashed here in
        // glfwGetMonitorWorkarea(NULL), 2026-09-30. The size alone, left
        // where it is: better off-centre than not started.
        LOG_WARN("Window: no monitor to centre on; sized only\n");
        glfwSetWindowSize(window, winW, winH);
        return;
    }
    glfwGetMonitorWorkarea(monitor, &wax, &way, &waw, &wah);
    if (waw <= 0 || wah <= 0)
    {
        // No work area reported (some drivers, and headless CI). The video
        // mode is a worse answer than the real thing but a better one than
        // a zero-sized window.
        const GLFWvidmode *mode = glfwGetVideoMode(monitor);
        glfwGetMonitorPos(monitor, &wax, &way);
        waw = mode->width;
        wah = mode->height;
    }

    const int32_t w = (std::min)(winW, waw);
    const int32_t h = (std::min)(winH, wah);
    glfwSetWindowPos(window, wax + (waw - w) / 2, way + (wah - h) / 2);
    glfwSetWindowSize(window, w, h);
}

void captureOverlayMouseButtonCb(GLFWwindow *window, int32_t button, int32_t action, int32_t /*mods*/)
{
    RECORD_CALL();
    const KaiwaMode captureMode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    if (captureMode != KaiwaMode::OCR && captureMode != KaiwaMode::WatchSelect)
    {
        return;
    }

    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
    {
        pointerAtEvent(window, &initial_x, &initial_y);
        current_x = initial_x;
        current_y = initial_y;
        selection_started = true;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE)
    {
        selection_started = false;
        double x, y;
        pointerAtEvent(window, &x, &y);
        g_pointerKnown = false; // the next capture starts from the pointer as it is

        // Normalize the rectangle: the rubber band is drawn for a drag in any
        // direction, so a right-to-left or bottom-to-top drag has to capture the
        // same region instead of silently doing nothing.
        const double selLeft = (std::min)(initial_x, x);
        const double selTop = (std::min)(initial_y, y);
        const double selRight = (std::max)(initial_x, x);
        const double selBottom = (std::max)(initial_y, y);

        // A click to pick a word for the screen text mode (spec 067 D6): the
        // point where it went down, in the desktop's units, whatever the
        // size of the drag.
        if (kaiwaPickWord.exchange(false, std::memory_order_acq_rel))
        {
            int32_t pickX = 0, pickY = 0;
            glfwGetWindowPos(window, &pickX, &pickY);
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            Kaiwa::Platform::Overlay::hide(window);
            Kaiwa::ScreenText::Session::get().lookupAt(Kaiwa::ScreenText::Point{
                static_cast<int32_t>(initial_x) + pickX, static_cast<int32_t>(initial_y) + pickY});
            return;
        }

        // DPI-aware minimum selection threshold (10 logical px)
        float xscale = 1.0f, yscale = 1.0f;
        glfwGetWindowContentScale(window, &xscale, &yscale);
        const double minW = 10.0 * static_cast<double>(xscale);
        const double minH = 10.0 * static_cast<double>(yscale);
        if (selRight - selLeft < minW || selBottom - selTop < minH)
        {
            return;
        }

        // Convert window-local coordinates to screen coordinates so that
        // the screen capture and popup placement
        // work correctly on any monitor, not just the primary one.
        int32_t winPosX = 0, winPosY = 0;
        glfwGetWindowPos(window, &winPosX, &winPosY);
        double screenInitX = selLeft + winPosX;
        double screenInitY = selTop + winPosY;
        double screenEndX = selRight + winPosX;
        double screenEndY = selBottom + winPosY;

        // Watch mode: remember the region and start the capture loop instead of
        // performing a one-shot capture.
        if (captureMode == KaiwaMode::WatchSelect)
        {
            if (kaiwaHearSelecting.load(std::memory_order_relaxed))
            {
                setHearArea(screenInitX, screenInitY, screenEndX - screenInitX, screenEndY - screenInitY);
            }
            else
            {
                setWatchRegion(screenInitX, screenInitY, screenEndX - screenInitX, screenEndY - screenInitY);
            }
            if (kaiwaHearSelecting.load(std::memory_order_relaxed))
            {
                kaiwaHearSelecting.store(false, std::memory_order_relaxed);
            }
            else
            {
                kaiwaWatchOn.store(true, std::memory_order_relaxed);
            }
            kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
            Kaiwa::Platform::Overlay::hide(window);
            return;
        }

        // The overlay goes first, before anything reads the screen, and the
        // mode with it: the selection is over.
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        Kaiwa::Platform::Overlay::hide(window);
#ifdef KAIWA_HAS_PADDLEOCR
        readSelection(screenInitX, screenInitY, screenEndX - screenInitX, screenEndY - screenInitY);
#else
        LOG_WARN("Capture ignored: this build has no OCR engine\n");
#endif
    }
}

void captureOverlayKeystrokeCb(GLFWwindow * /*window*/, int32_t key, int32_t /*scancode*/, int32_t action,
                               int32_t /*mods*/)
{
    RECORD_CALL();
    if (key == GLFW_KEY_LEFT_SHIFT && action == GLFW_PRESS)
    {
        LOG_DEBUG("Shift pressed\n");
    }

    if (key == GLFW_KEY_F10 && action == GLFW_PRESS)
    {
        LOG_DEBUG("Exiting application\n");
        isAppRunning = false;
        glfwSetWindowShouldClose(overlayWindow, GLFW_TRUE);
    }

    if (key == GLFW_KEY_ESCAPE && action == GLFW_PRESS)
    {
        dismissWithEscape();
    }
}

void dismissWithEscape()
{
    RECORD_CALL();
    LOG_DEBUG("Escape: mode {}\n", static_cast<int32_t>(kaiwaCurrentMode.load(std::memory_order_relaxed)));
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::WatchSelect &&
        kaiwaHearSelecting.load(std::memory_order_relaxed))
    {
        // Hear is armed before its area is chosen so the speech model can
        // load. Cancelling that selection must not leave an area-less Hear
        // session running (or make the next Watch selection look like Hear).
        kaiwaHearSelecting.store(false, std::memory_order_relaxed);
        kaiwaHearSession.store(false, std::memory_order_relaxed);
        KaiwaUI::WatchHearing::end();
        kaiwaCurrentMode.store(kaiwaWatchOn.load(std::memory_order_relaxed) ? KaiwaMode::Watch : KaiwaMode::Idle,
                               std::memory_order_relaxed);
        return;
    }
    if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
    {
        SnippetProcessor::get().clearSnippet();
        // If OCR popups are still open, return to where the lookup came from
        // (OCR_result, or Watch so the capture loop resumes) instead of Idle,
        // so only the word info window closes on the first ESC press.
        if (hasOcrPopups())
        {
            kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed), std::memory_order_relaxed);
            return;
        }
    }

#ifdef KAIWA_HAS_PADDLEOCR
    if (!kaiwaWatchOn.load(std::memory_order_relaxed))
    {
        Kaiwa::OCR::OCRManager::get().cancel();
    }
#endif
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    // On Wayland the overlay held the keyboard only to hear this key
    // (presentOcrResult): hidden again, the keyboard goes back to the
    // window it came from.
    if (Kaiwa::Platform::session().session == Kaiwa::Platform::SessionType::Wayland)
    {
        Kaiwa::Platform::Overlay::hide(overlayWindow);
    }
}

GLFWwindow *captureOverlayInit()
{
    RECORD_CALL();
    const OverlayBounds bounds = overlayBounds();

    // Created hidden, undecorated and topmost, and shown only once it is
    // fully transparent. Created with the default hints it was shown at
    // once - screen-sized, decorated, opaque and not yet drawn into - and
    // stayed a white window until the first frames set its opacity and
    // style: a white flash at every start (reported 2026-09-26).
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
    applyContextHints();
    hintKaiwaWindowIdentity();
    GLFWwindow *win = glfwCreateWindow(bounds.width, bounds.height, "KaiwaLens", nullptr, nullptr);
    glfwDefaultWindowHints();
    if (!win)
    {
        glfwTerminate();
        return nullptr;
    }
    if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::MacOS)
    {
        // GLFW's "floating" level does not reach a full-screen video's Space
        // on macOS: the capture overlay joins every Space, above it (spec 028
        // T035). It takes the keyboard - the selection's Escape, Settings.
        Kaiwa::Platform::Overlay::configure(win, {/*topmost=*/true, /*noActivate=*/false, /*toolWindow=*/true});
    }
    // The tray icon is the application's one handle (owner, 2026-10-07).
    Kaiwa::Platform::Overlay::keepOffTaskbar(win);

    glfwMakeContextCurrent(win);
    // Idle's own opacity (main.cc sets it every idle frame): the window
    // exists and is visible, as every screen that raises it expects, but
    // shows nothing until one does.
    glfwSetWindowOpacity(win, 0.0f);

    glfwSetWindowAttrib(win, GLFW_FLOATING, GLFW_TRUE);
    glfwSetWindowAttrib(win, GLFW_RESIZABLE, GLFW_TRUE);
    // A floor on the resizable overlay (UI-LAY-004, NC-2). Every ImGui
    // window in this shell but one is positioned at 0,0 with NoResize and
    // sized to the viewport, so THIS is the size the user can actually
    // drag - and nothing stopped them dragging it to nothing. 640x480
    // clears the widest fixed content in the tree (620px) with room for
    // padding; below that the layout has never been looked at, which is
    // exactly what the non-conformance said.
    glfwSetWindowSizeLimits(win, 640, 480, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSetWindowAttrib(win, GLFW_DECORATED, GLFW_FALSE);
    // No GLFW_TRANSPARENT_FRAMEBUFFER here: a hint applies to the NEXT
    // window created, and one used to be set on this line, after the
    // window above already existed - it never applied (found writing spec
    // 025, research R3). This window is opaque and uses window opacity;
    // the popup host is the window that is created with the hint.
    glfwSetCursorPosCallback(win, captureOverlayCursorPositionCb);
    glfwSetMouseButtonCallback(win, captureOverlayMouseButtonCb);
    glfwSetWindowFocusCallback(win, overlayWindowFocusCb);
    glfwSetCursorEnterCallback(win, overlayWindowFocusCb);
    glfwSetKeyCallback(win, captureOverlayKeystrokeCb);
    glfwSetWindowPos(win, bounds.x, bounds.y);
    if (Kaiwa::Platform::session().system == Kaiwa::Platform::System::MacOS)
    {
        // Not shown here on macOS. main.cc hides the overlay before its
        // loop, and a window shown and hidden again before the event loop
        // has run once never gets its place on the screen: the window server
        // keeps it at 0x0, and every later show is invisible (2026-09-30:
        // no KaiwaLens window ever appeared on the Mac). The first screen
        // that needs it shows it, from the loop.
        return win;
    }
    glfwShowWindow(win); // now, transparent and in place
    glfwFocusWindow(win);
    return win;
}
