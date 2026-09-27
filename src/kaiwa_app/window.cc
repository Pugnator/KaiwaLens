#include "kaiwa_app.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <thread>
#include <chrono>
#include <fstream>
#include <iostream>
#include "rc.hpp"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#include "kaiwa/platform/overlay.hpp"
#include "kaiwa/platform/display.hpp"
#include "kaiwa/platform/platform.hpp"
#include "window_identity.hpp"
#include "glad/glad.h"
#include "kaiwa_snippet.hpp"
#include "ocr/ocr_engine.hpp"
#include <nlohmann/json.hpp>
#include "logger/log.hpp"
#include "metrics/profiler.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#include "ocr/image_utils.hpp"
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

void overlayWindowFocusCb(GLFWwindow * /*window*/, int focused)
{
    RECORD_CALL();

    // else keep focus on the overlay window
    if (!focused)
    {
        /// LOG_DEBUG("Overlay window lost focus\n");
    }
    else
    {
        // LOG_DEBUG("Overlay window gained focus\n");
    }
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
    int windowTopLeftX = 0;
    int windowTopLeftY = 0;
    glfwGetWindowPos(window, &windowTopLeftX, &windowTopLeftY);
    *x = windowTopLeftX + static_cast<int>(std::floor(relativeCursorX));
    *y = windowTopLeftY + static_cast<int>(std::floor(relativeCursorY));
}

GLFWmonitor *getMonitorAtCursor()
{
    RECORD_CALL();
    return Kaiwa::Platform::Display::monitorAtPointer();
}

void centerWindowOnCursorMonitor(GLFWwindow *window, int winW, int winH)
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
    int wax = 0, way = 0, waw = 0, wah = 0;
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

    const int w = (std::min)(winW, waw);
    const int h = (std::min)(winH, wah);
    glfwSetWindowPos(window, wax + (waw - w) / 2, way + (wah - h) / 2);
    glfwSetWindowSize(window, w, h);
}

void captureOverlayMouseButtonCb(GLFWwindow *window, int button, int action, int /*mods*/)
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

        // DPI-aware minimum selection threshold (10 logical px)
        float xscale = 1.0f, yscale = 1.0f;
        glfwGetWindowContentScale(window, &xscale, &yscale);
        const double minW = 10.0 * xscale;
        const double minH = 10.0 * yscale;
        if (selRight - selLeft < minW || selBottom - selTop < minH)
        {
            return;
        }

        // Convert window-local coordinates to screen coordinates so that
        // the screen capture and popup placement
        // work correctly on any monitor, not just the primary one.
        int winPosX = 0, winPosY = 0;
        glfwGetWindowPos(window, &winPosX, &winPosY);
        double screenInitX = selLeft + winPosX;
        double screenInitY = selTop + winPosY;
        double screenEndX = selRight + winPosX;
        double screenEndY = selBottom + winPosY;

        // Watch mode: remember the region and start the capture loop instead of
        // performing a one-shot capture.
        if (captureMode == KaiwaMode::WatchSelect)
        {
            setWatchRegion(screenInitX, screenInitY, screenEndX - screenInitX, screenEndY - screenInitY);
            kaiwaCurrentMode.store(KaiwaMode::Watch, std::memory_order_relaxed);
            Kaiwa::Platform::Overlay::hide(window);
            return;
        }

#ifdef KAIWA_HAS_PADDLEOCR
        // On Windows the overlay is a layered window, which BitBlt leaves out
        // of the picture. On Linux it is an ordinary window and would be read
        // with the screen - OCR saw only the overlay. Hidden first, with a
        // moment for what was under it to be drawn again [H] (spec 026 US3).
        if (Kaiwa::Platform::session().system != Kaiwa::Platform::System::Windows)
        {
            Kaiwa::Platform::Overlay::hide(window);
            std::this_thread::sleep_for(std::chrono::milliseconds(120));
        }
        // Capture screen region and submit to OCR engine
        double w = screenEndX - screenInitX;
        double h = screenEndY - screenInitY;
        // The platform reads the screen (spec 026 T015); an empty capture
        // is an error it has logged, never a black image.
        const Kaiwa::Platform::Image capture = Kaiwa::Platform::ScreenCapture::grab(
            {static_cast<int>(screenInitX), static_cast<int>(screenInitY), static_cast<int>(w), static_cast<int>(h)});
        {
            cv::Mat mat = Kaiwa::OCR::imageToMat(capture);
            if (!mat.empty())
            {
                auto &ocrMgr = Kaiwa::OCR::OCRManager::get();
                // Give the capture a visible sign of life (#278) — the overlay is
                // minimized immediately below, so its own indicator is never seen.
                noteCaptureSubmitted(screenInitX, screenInitY, ocrMgr.isReady());
                ocrMgr.submitCapture(mat, screenInitX, screenInitY, w, h);
            }
        }
#else
        LOG_WARN("Capture ignored: this build has no OCR engine\n");
#endif
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        Kaiwa::Platform::Overlay::hide(window);
    }
}

void captureOverlayKeystrokeCb(GLFWwindow * /*window*/, int key, int /*scancode*/, int action, int /*mods*/)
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
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::Lookup)
        {
            SnippetProcessor::get().clearSnippet();
            // If OCR popups are still open, return to where the lookup came from
            // (OCR_result, or Watch so the capture loop resumes) instead of Idle,
            // so only the word info window closes on the first ESC press.
            if (hasOcrPopups())
            {
                kaiwaCurrentMode.store(kaiwaLookupReturnMode.load(std::memory_order_relaxed),
                                       std::memory_order_relaxed);
                return;
            }
        }

        // Reset decorated-window attributes when leaving KotobaBattle so the
        // overlay doesn't remain in a non-transparent, non-passthrough state.
        if (kaiwaCurrentMode.load(std::memory_order_relaxed) == KaiwaMode::KotobaBattle)
        {
            glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
            glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
        }

        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
    }
}

GLFWwindow *captureOverlayInit()
{
    RECORD_CALL();
    GLFWmonitor *display = getMonitorAtCursor();
    const GLFWvidmode *mode = glfwGetVideoMode(display);

    // Created hidden, undecorated and topmost, and shown only once it is
    // fully transparent. Created with the default hints it was shown at
    // once - screen-sized, decorated, opaque and not yet drawn into - and
    // stayed a white window until the first frames set its opacity and
    // style: a white flash at every start (reported 2026-09-26).
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
    hintKaiwaWindowIdentity();
    GLFWwindow *win = glfwCreateWindow(mode->width, mode->height, "KaiwaLens", nullptr, nullptr);
    glfwDefaultWindowHints();
    if (!win)
    {
        glfwTerminate();
        return nullptr;
    }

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
    int monX = 0, monY = 0;
    glfwGetMonitorPos(display, &monX, &monY);
    glfwSetWindowPos(win, monX, monY);
    glfwShowWindow(win); // now, transparent and in place
    glfwFocusWindow(win);
    return win;
}
