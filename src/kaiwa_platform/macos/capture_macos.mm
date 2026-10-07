/// @file capture_macos.mm
/// @brief Screen capture on macOS (spec 028 T032, research R7):
/// ScreenCaptureKit's one-shot screenshot.
///
/// The display under the selection is read with KaiwaLens's floating windows
/// left out - the capture overlay, the popups, the card, the tour's dim and
/// caption - so the overlay needs no hiding first (window.cc hides it on the
/// other systems). Its ordinary windows stay in the picture: the practice
/// page is what the tour asks the learner to capture. The picture is taken at one pixel per point, the
/// desktop unit the application places its popups in, as the Wayland
/// capture resamples to one pixel per desktop unit; a Retina display's full
/// resolution waits for the application to honour Image::scale.
///
/// ScreenCaptureKit answers on its own queue; grab() waits for it for 2 s
/// [H], never for anything that needs the main thread. Screen Recording is
/// read with CGPreflightScreenCaptureAccess and asked for only by
/// askPermission(), after the application has explained why (FR-006).

#include "kaiwa/platform/capture.hh"
#include "macos_internal.hh"
#include "macos_strings.hh"

#import <CoreGraphics/CoreGraphics.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <cstdint>
#include <chrono>
#include <cmath>
#include <format>
#include <mutex>
#include <unistd.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kWhereToGrant = "System Settings, Privacy & Security, Screen Recording";

std::mutex g_mutex;
std::string g_lastError;

Image fail(std::string why)
{
    LOG_INFO("ScreenCapture: {}\n", why);
    std::lock_guard lock(g_mutex);
    g_lastError = std::move(why);
    return {};
}

/// What can be shared now, and so the displays and this application;
/// nothing (and @p error) when ScreenCaptureKit did not answer in time.
SCShareableContent *shareableContent(std::string &error)
{
    __block SCShareableContent *found = nil;
    __block NSError *failure = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *content, NSError *e) {
                                                   found = content;
                                                   failure = e;
                                                   dispatch_semaphore_signal(done);
                                                 }];
    // Waited for on purpose: the capture contract is synchronous, and since
    // 0.80.6 it is called on the screen-reading thread, never the main one.
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) != 0)
    {
        error = "ScreenCaptureKit did not say what can be shared within 2 s";
        return nil;
    }
    if (found == nil)
    {
        error = failure != nil ? MacOS::fromNSString(failure.localizedDescription) : "ScreenCaptureKit shares nothing";
    }
    return found;
}

/// A CGImage's pixels as BGRA rows, the format every capture gives.
bool toBgra(CGImageRef picture, Image &image)
{
    image.width = static_cast<int32_t>(CGImageGetWidth(picture));
    image.height = static_cast<int32_t>(CGImageGetHeight(picture));
    image.stride = image.width * 4;
    image.pixels.assign(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(image.height), 0);
    CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
    // 32-bit little-endian with alpha first: B, G, R, A in memory.
    CGContextRef context = CGBitmapContextCreate(
        image.pixels.data(), static_cast<std::size_t>(image.width), static_cast<std::size_t>(image.height), 8,
        static_cast<std::size_t>(image.stride), space,
        static_cast<uint32_t>(kCGImageAlphaPremultipliedFirst) | static_cast<uint32_t>(kCGBitmapByteOrder32Little));
    CGColorSpaceRelease(space);
    if (context == nullptr)
    {
        return false;
    }
    CGContextDrawImage(context, CGRectMake(0, 0, image.width, image.height), picture);
    CGContextRelease(context);
    return true;
}
} // namespace

namespace ScreenCapture
{
Image grab(const Rect &area)
{
    const auto started = std::chrono::steady_clock::now();
    if (area.empty())
    {
        return fail("an empty area was asked for");
    }
    if (!CGPreflightScreenCaptureAccess())
    {
        return fail(std::string("Screen Recording is not allowed for KaiwaLens (") + kWhereToGrant + ")");
    }

    std::string error;
    SCShareableContent *content = shareableContent(error);
    if (content == nil)
    {
        return fail(error);
    }
    // The display holding the selection's centre; GLFW's desktop units and
    // ScreenCaptureKit's display frames are both points from the primary
    // display's top-left corner.
    const CGPoint centre = CGPointMake(area.x + area.width / 2.0, area.y + area.height / 2.0);
    SCDisplay *display = nil;
    for (SCDisplay *candidate in content.displays)
    {
        if (CGRectContainsPoint(candidate.frame, centre))
        {
            display = candidate;
            break;
        }
    }
    if (display == nil)
    {
        return fail("the selection lies on no display");
    }
    // Left out: this program's floating windows, above the normal level (0).
    // Not the whole application: that took the practice page out too, and the
    // tour's capture read whatever was behind it (2026-09-30).
    NSMutableArray<SCWindow *> *floating = [NSMutableArray array];
    for (SCWindow *window in content.windows)
    {
        if (window.owningApplication.processID == getpid() && window.windowLayer != 0)
        {
            [floating addObject:window];
        }
    }
    SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:display excludingWindows:floating];
    const CGRect onDisplay = CGRectIntersection(
        CGRectMake(area.x - display.frame.origin.x, area.y - display.frame.origin.y, area.width, area.height),
        CGRectMake(0, 0, display.frame.size.width, display.frame.size.height));
    if (CGRectIsEmpty(onDisplay))
    {
        return fail("the area is off the screen");
    }
    SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
    config.sourceRect = onDisplay;
    config.width = static_cast<size_t>(std::lround(onDisplay.size.width)); // one pixel per point
    config.height = static_cast<size_t>(std::lround(onDisplay.size.height));
    config.pixelFormat = kCVPixelFormatType_32BGRA;
    config.showsCursor = NO;

    __block CGImageRef picture = nullptr;
    __block NSError *failure = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [SCScreenshotManager captureImageWithFilter:filter
                                  configuration:config
                              completionHandler:^(CGImageRef result, NSError *e) {
                                if (result != nullptr)
                                {
                                    picture = CGImageRetain(result);
                                }
                                failure = e;
                                dispatch_semaphore_signal(done);
                              }];
    // As above: synchronous by contract, off the main thread.
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) != 0)
    {
        return fail("ScreenCaptureKit gave no picture within 2 s");
    }
    if (picture == nullptr)
    {
        return fail(failure != nil ? MacOS::fromNSString(failure.localizedDescription) : "ScreenCaptureKit gave no picture");
    }
    Image image;
    const bool converted = toBgra(picture, image);
    CGImageRelease(picture);
    if (!converted)
    {
        return fail("the picture could not be read");
    }
    image.originX = static_cast<int32_t>(std::lround(display.frame.origin.x + onDisplay.origin.x));
    image.originY = static_cast<int32_t>(std::lround(display.frame.origin.y + onDisplay.origin.y));
    image.scale = 1.0f;
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
    LOG_INFO("ScreenCapture: {}x{} at {},{} on display {} in {:.1f} ms (screencapturekit)\n", image.width,
             image.height, image.originX, image.originY, display.displayID, ms);
    std::lock_guard lock(g_mutex);
    g_lastError.clear();
    return image;
}

std::string lastError()
{
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

ServiceState state()
{
    return CGPreflightScreenCaptureAccess() ? ServiceState::Ready : ServiceState::Refused;
}

bool permitted()
{
    return CGPreflightScreenCaptureAccess();
}

void askPermission()
{
    // macOS shows its prompt the first time only; afterwards this adds the
    // program to the list in System Settings, where it is switched on.
    const bool granted = CGRequestScreenCaptureAccess();
    LOG_INFO("ScreenCapture: Screen Recording asked for: {}\n", granted ? "granted" : "not granted yet");
}
} // namespace ScreenCapture

ServiceChoice MacOS::captureChoice()
{
    const bool granted = CGPreflightScreenCaptureAccess();
    return {"ScreenCapture", "screencapturekit", granted ? ServiceState::Ready : ServiceState::Refused,
            granted ? std::string() : std::string("Screen Recording not allowed: ") + kWhereToGrant};
}

} // namespace Kaiwa::Platform
