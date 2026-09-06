/**
 * @file watch_window.cc
 * @brief Watch zone (issue #273): continuously re-capture a selected screen
 *        region and re-OCR it when its content changes.
 *
 * Flow: Ctrl+Alt+W → KaiwaMode::WatchSelect (rubber-band selection, same UI as
 * one-shot OCR) → mouse-up stores the region via setWatchRegion() and enters
 * KaiwaMode::Watch. drawKaiwa_watchWindow() then runs once per rendered frame:
 * on a throttled interval it captures the region, compares it against the
 * previous capture, and submits it to the OCR worker only when the pixels
 * actually changed — an unchanged subtitle costs one small BitBlt and one
 * absdiff, no inference. Results are presented without taking focus so the
 * video keeps playing undisturbed. Ctrl+Alt+W again exits.
 */

#include "kaiwa_app.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"
// LOG_WARN/LOG_ERROR are defined here, not by the project logger. This must be
// unconditional: the no-PaddleOCR branch below logs a warning, and pulling the
// macro in only under KAIWA_HAS_PADDLEOCR meant that branch never compiled.
#include "ocr/ocr_log.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>

#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/image_utils.hpp"
#include "ocr/ocr_manager.hpp"
#include <opencv2/core.hpp>
#include "metrics/profiler.hpp"
#endif

namespace
{
struct WatchState
{
    double x = 0, y = 0, w = 0, h = 0;
    double intervalSec = 0.4;
    double diffThreshold = 2.0;
    double lastCaptureTime = 0.0;
#ifdef KAIWA_HAS_PADDLEOCR
    cv::Mat prevFrame;
#endif
};

WatchState g_watch;

#ifdef KAIWA_HAS_PADDLEOCR
/// Mean absolute per-pixel difference against the previous capture.
/// Cheap on a subtitle-strip-sized region; the threshold absorbs
/// compression/dithering noise so a static frame never reaches OCR.
bool frameChanged(const cv::Mat &frame)
{
    if (g_watch.prevFrame.empty() || frame.size() != g_watch.prevFrame.size() ||
        frame.type() != g_watch.prevFrame.type())
    {
        return true;
    }

    cv::Mat diff;
    cv::absdiff(frame, g_watch.prevFrame, diff);
    const cv::Scalar mean = cv::mean(diff);
    const double score = (mean[0] + mean[1] + mean[2]) / 3.0;
    return score > g_watch.diffThreshold;
}
#endif
} // namespace

void setWatchRegion(double x, double y, double w, double h)
{
    RECORD_CALL();
    g_watch.x = x;
    g_watch.y = y;
    g_watch.w = w;
    g_watch.h = h;
    g_watch.lastCaptureTime = 0.0; // capture immediately on the first tick
#ifdef KAIWA_HAS_PADDLEOCR
    g_watch.prevFrame.release();
#endif

    // Read the tuning once per watch session — not per frame (settings reads
    // walk a locked YAML tree).
    const auto &settings = Settings::SettingsManager::get();
    g_watch.intervalSec = settings.getInt("ocr.watch.interval_ms", 400) / 1000.0;
    g_watch.diffThreshold = settings.getFloat("ocr.watch.diff_threshold", 2.0f);

    LOG_INFO("Watch zone armed: ({:.0f},{:.0f}) {:.0f}x{:.0f}, interval {:.0f}ms, threshold {:.1f}\n", x, y, w, h,
             g_watch.intervalSec * 1000.0, g_watch.diffThreshold);
}

void drawKaiwa_watchWindow()
{
    RECORD_CALL();
    // The overlay stays hidden while watching; the popups are the only UI.
    glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_TRUE);
    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_TRUE)
    {
        glfwSetWindowOpacity(overlayWindow, 0.0f);
    }

#ifdef KAIWA_HAS_PADDLEOCR
    auto &ocrMgr = Kaiwa::OCR::OCRManager::get();

    const double now = glfwGetTime();
    if (now - g_watch.lastCaptureTime >= g_watch.intervalSec && g_watch.w >= 1.0 && g_watch.h >= 1.0)
    {
        g_watch.lastCaptureTime = now;

        HBITMAP bitmap = takeScreenshot(g_watch.x, g_watch.y, g_watch.w, g_watch.h);
        if (bitmap)
        {
            cv::Mat frame = Kaiwa::OCR::hbitmapToMat(bitmap);
            ::DeleteObject(bitmap);
            if (!frame.empty() && frameChanged(frame))
            {
                g_watch.prevFrame = frame.clone();
                // Watch mode refreshes continuously; a per-frame toast would be noise.
                hideCaptureStatus();
                // Latest-wins single-slot queue: a burst of changes never backs up.
                ocrMgr.submitCapture(std::move(frame), g_watch.x, g_watch.y, g_watch.w, g_watch.h);
            }
        }
    }

    // Refresh popups when a result lands; never take focus away from the video.
    presentOcrResult(/*takeFocus=*/false);
#else
    // Watch mode needs the native OCR engine.
    LOG_WARN("Watch mode unavailable: built without PaddleOCR\n");
    kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
#endif
}
