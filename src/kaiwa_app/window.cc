#include "kaiwa_app.hpp"
#include "ui_text.hpp"

#include <algorithm>
#include <fstream>
#include <iostream>
#include "rc.hpp"
#include <gdiplus.h>
#include <oleacc.h>
#include <UIAutomation.h>
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include "glad/glad.h"
#include "kaiwa_snippet.hpp"
#include "kaiwa_ocr.hpp"
#include <nlohmann/json.hpp>
#include "logger/log.hpp"

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#include "ocr/image_utils.hpp"
#include "metrics/profiler.hpp"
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
#ifndef KAIWA_HAS_PADDLEOCR
std::map<std::string, OCRRequest> ocrids;
#endif

void overlayWindowFocusCb(GLFWwindow *window, int focused)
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

void captureOverlayCursorPositionCb(GLFWwindow *window, double x, double y)
{
    RECORD_CALL();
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
    // Use Win32 to find which monitor contains the cursor
    POINT pt;
    GetCursorPos(&pt);
    HMONITOR hMon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);

    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    GetMonitorInfo(hMon, &mi);
    int monX = mi.rcMonitor.left;
    int monY = mi.rcMonitor.top;

    // Match against GLFW monitors by position
    int count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int i = 0; i < count; ++i)
    {
        int mx = 0, my = 0;
        glfwGetMonitorPos(monitors[i], &mx, &my);
        if (mx == monX && my == monY)
        {
            return monitors[i];
        }
    }
    return glfwGetPrimaryMonitor();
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

void captureOverlayMouseButtonCb(GLFWwindow *window, int button, int action, int mods)
{
    RECORD_CALL();
    const KaiwaMode captureMode = kaiwaCurrentMode.load(std::memory_order_relaxed);
    if (captureMode != KaiwaMode::OCR && captureMode != KaiwaMode::WatchSelect)
    {
        return;
    }

    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_PRESS)
    {
        glfwGetCursorPos(window, &initial_x, &initial_y);
        current_x = initial_x;
        current_y = initial_y;
        selection_started = true;
    }
    if (button == GLFW_MOUSE_BUTTON_LEFT && action == GLFW_RELEASE)
    {
        selection_started = false;
        double x, y;
        glfwGetCursorPos(window, &x, &y);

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
        // takeScreenshot (BitBlt on the desktop DC) and popup placement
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
            MinimizeToTray(glfwGetWin32Window(window));
            return;
        }

#ifdef KAIWA_HAS_PADDLEOCR
        // Capture screen region and submit to OCR engine
        double w = screenEndX - screenInitX;
        double h = screenEndY - screenInitY;
        HBITMAP bitmap = takeScreenshot(screenInitX, screenInitY, w, h);
        if (bitmap)
        {
            cv::Mat mat = Kaiwa::OCR::hbitmapToMat(bitmap);
            ::DeleteObject(bitmap);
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
        // Update globals to screen coordinates for ocrWindowSector
        initial_x = screenInitX;
        initial_y = screenInitY;
        std::thread ocrThread(ocrWindowSector, screenEndX, screenEndY);
        ocrThread.detach();
#endif
        kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        MinimizeToTray(glfwGetWin32Window(window));
    }
}

void captureOverlayKeystrokeCb(GLFWwindow *window, int key, int scancode, int action, int mods)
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

std::vector<BYTE> HBITMAPToByteArray(HBITMAP hBitmap, const CLSID *format)
{
    RECORD_CALL();
    std::vector<BYTE> buffer;
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    ULONG_PTR gdiplusToken;
    Gdiplus::GdiplusStartup(&gdiplusToken, &gdiplusStartupInput, nullptr);

    Gdiplus::Bitmap bitmap(hBitmap, nullptr);
    IStream *stream = nullptr;
    CreateStreamOnHGlobal(nullptr, TRUE, &stream);

    bitmap.Save(stream, format, nullptr);

    // Copy stream content to byte array
    STATSTG statstg;
    stream->Stat(&statstg, STATFLAG_NONAME);
    ULONG size = statstg.cbSize.LowPart;
    buffer.resize(size);

    LARGE_INTEGER liZero = {};
    stream->Seek(liZero, STREAM_SEEK_SET, nullptr);
    stream->Read(buffer.data(), size, nullptr);

    stream->Release();
    Gdiplus::GdiplusShutdown(gdiplusToken);
    return buffer;
}

CLSID GetEncoderClsid(const wchar_t *format)
{
    RECORD_CALL();
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0)
    {
        return CLSID();
    }

    std::vector<BYTE> buffer(size);
    Gdiplus::ImageCodecInfo *pEncoders = reinterpret_cast<Gdiplus::ImageCodecInfo *>(buffer.data());
    Gdiplus::GetImageEncoders(num, size, pEncoders);

    for (UINT i = 0; i < num; i++)
    {
        if (wcscmp(pEncoders[i].MimeType, format) == 0)
        {
            return pEncoders[i].Clsid;
        }
    }
    return CLSID();
}

HBITMAP takeScreenshot(double x, double y, double width, double height)
{
    RECORD_CALL();
    HDC hScreenDC = GetDC(nullptr);
    HDC hMemoryDC = CreateCompatibleDC(hScreenDC);
    HBITMAP hBitmap = CreateCompatibleBitmap(hScreenDC, width, height);
    HBITMAP hOldBitmap = static_cast<HBITMAP>(SelectObject(hMemoryDC, hBitmap));
    BitBlt(hMemoryDC, 0, 0, width, height, hScreenDC, x, y, SRCCOPY);
    hBitmap = static_cast<HBITMAP>(SelectObject(hMemoryDC, hOldBitmap));
    SelectObject(hMemoryDC, hBitmap);
    DeleteDC(hMemoryDC);
    ReleaseDC(nullptr, hScreenDC);
    return hBitmap;
}

void saveImage2File(const std::vector<BYTE> &imageData, const std::string &filename)
{
    RECORD_CALL();
    std::ofstream file(filename, std::ios::binary);
    if (file)
    {
        file.write(reinterpret_cast<const char *>(imageData.data()), imageData.size());
        file.close();
        LOG_DEBUG("Image saved to {}\n", filename.c_str());
    }
    else
    {
        LOG_DEBUG("Failed to save image to {}\n", filename.c_str());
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

HWND CreateHiddenWindow()
{
    RECORD_CALL();
    const char *className = "HiddenTrayWindowClass";
    WNDCLASSEX wcex = {sizeof(WNDCLASSEX)};
    wcex.style = CS_HREDRAW | CS_VREDRAW;
    wcex.lpfnWndProc = WindowProc;
    wcex.hInstance = GetModuleHandle(nullptr);
    wcex.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wcex.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wcex.lpszClassName = className;

    if (!RegisterClassEx(&wcex))
    {
        // Wide, so the text survives any system code page (spec 024, FR-012).
        MessageBoxW(nullptr, KaiwaUI::Text::wide(KaiwaUI::Text::tr("common.window_failed")).c_str(),
                    KaiwaUI::Text::wide(KaiwaUI::Text::tr("common.error")).c_str(), MB_OK | MB_ICONERROR);
        return nullptr;
    }

    HWND hWnd = CreateWindowEx(0, className, "Hidden Window", WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, CW_USEDEFAULT, 300,
                               200, nullptr, nullptr, GetModuleHandle(nullptr), nullptr);
    return hWnd;
}
