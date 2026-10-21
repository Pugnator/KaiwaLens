/// @file screen_stream_macos.mm
/// @brief Screen stream on macOS (spec 067 T039, contracts/screen-stream.md):
/// an SCStream of the display under the point.
///
/// The filter leaves this whole application out (G3), so no window is
/// tracked. The picture is in the display's own pixels, Image::scale pixels per
/// point (owner's decision 2026-10-21 after MAC-03); ScreenCapture::grab still
/// gives one per point, so G4 does not hold on macOS yet. ScreenCaptureKit delivers on its own queue; the newest complete
/// frame is kept here, with the dirty rectangles of every frame since the
/// last next() merged (G2). Measured (findings-macos.md): while the screen
/// changes, the stream reports small dirty rectangles and goes idle between
/// changes; the first, still-screen runs reported the whole display every
/// frame, so the cache confirms every report by comparing tiles.
/// Nothing is written to disk (G7); stop() frees the pixels (G6).

#include "kaiwa/platform/screen_stream.hh"
#include "macos_internal.hh"
#include "macos_strings.hh"

#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <mutex>
#include <unistd.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kWhereToGrant = "System Settings, Privacy & Security, Screen Recording";
constexpr int kFrameIntervalMs = 100; // [H] until ocr.screen_text.interval_ms reaches this layer
constexpr std::size_t kMaxDamageRects = 64;

std::mutex g_mutex;
std::condition_variable g_arrived;
std::string g_lastError;

SCStream *g_stream = nil;
id<SCStreamOutput, SCStreamDelegate> g_sink = nil;
CGRect g_display = CGRectNull; // the followed display, in points
float g_scale = 1.0f;         // pixels per point of the stream
bool g_ownExcluded = false;   // the filter really holds this application
std::chrono::steady_clock::time_point g_exclusionChecked;
CGDirectDisplayID g_displayId = 0;

Image g_image;
uint64_t g_sequence = 0;
std::vector<Rect> g_damage;
bool g_damageKnown = false;

void setError(std::string why)
{
    LOG_INFO("ScreenStream: {}\n", why);
    std::lock_guard lock(g_mutex);
    g_lastError = std::move(why);
}

Rect boundingBox(const std::vector<Rect> &rects)
{
    int32_t left = rects.front().x;
    int32_t top = rects.front().y;
    int32_t right = left + rects.front().width;
    int32_t bottom = top + rects.front().height;
    for (const Rect &r : rects)
    {
        left = std::min(left, r.x);
        top = std::min(top, r.y);
        right = std::max(right, r.x + r.width);
        bottom = std::max(bottom, r.y + r.height);
    }
    return {left, top, right - left, bottom - top};
}

/// Whole and waited for, off the main thread (the capture contract's reason).
template <typename Start> bool blocking(Start start, std::string &error, const char *what)
{
    __block NSError *failure = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    start(^(NSError *e) {
      failure = e;
      dispatch_semaphore_signal(done);
    });
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    if (dispatch_semaphore_wait(done, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC)) != 0)
    {
        error = std::string("ScreenCaptureKit did not ") + what + " within 2 s";
        return false;
    }
    if (failure != nil)
    {
        error = MacOS::fromNSString(failure.localizedDescription);
        return false;
    }
    return true;
}

SCShareableContent *shareableContent(std::string &error)
{
    __block SCShareableContent *found = nil;
    __block NSError *failure = nil;
    dispatch_semaphore_t done = dispatch_semaphore_create(0);
    [SCShareableContent getShareableContentExcludingDesktopWindows:YES
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *content, NSError *e) {
                                                   found = content;
                                                   failure = e;
                                                   dispatch_semaphore_signal(done);
                                                 }];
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

/// An application with no window on screen is not in the list ScreenCaptureKit
/// gives (measured 2026-10-21), so a stream started before the first window
/// leaves this application in; @p excluded says whether it is left out now.
SCContentFilter *filterFor(SCShareableContent *content, SCDisplay *display, bool &excluded)
{
    NSMutableArray<SCRunningApplication *> *own = [NSMutableArray array];
    for (SCRunningApplication *application in content.applications)
    {
        if (application.processID == getpid())
        {
            [own addObject:application];
        }
    }
    excluded = own.count > 0;
    return [[SCContentFilter alloc] initWithDisplay:display excludingApplications:own exceptingWindows:@[]];
}

/// The display's own pixels, not one per point: small text reads better
/// (findings-macos.md, MAC-03: 11 pt, 0.0 % against 2.5 % character error).
float pixelsPerPoint(SCContentFilter *filter)
{
    return std::max(1.0f, filter.pointPixelScale);
}

SCStreamConfiguration *configFor(SCDisplay *display, float scale)
{
    SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
    config.width = static_cast<size_t>(std::lround(display.frame.size.width * scale));
    config.height = static_cast<size_t>(std::lround(display.frame.size.height * scale));
    config.minimumFrameInterval = CMTimeMake(kFrameIntervalMs, 1000);
    config.pixelFormat = kCVPixelFormatType_32BGRA;
    config.showsCursor = NO;
    config.queueDepth = 3;
    return config;
}

/// Keeps the newest complete frame and the damage since next() last took it.
void keep(CMSampleBufferRef buffer)
{
    CFArrayRef attachments = CMSampleBufferGetSampleAttachmentsArray(buffer, false);
    if (attachments == nullptr || CFArrayGetCount(attachments) == 0)
    {
        return;
    }
    NSDictionary *info = (__bridge NSDictionary *)CFArrayGetValueAtIndex(attachments, 0);
    NSNumber *status = info[SCStreamFrameInfoStatus];
    if (status == nil || status.integerValue != SCFrameStatusComplete)
    {
        return; // idle, blank, suspended: nothing new
    }
    CVImageBufferRef pixels = CMSampleBufferGetImageBuffer(buffer);
    if (pixels == nullptr)
    {
        return;
    }

    float scale = 1.0f;
    {
        std::lock_guard lock(g_mutex);
        scale = g_scale;
    }
    std::vector<Rect> damage;
    bool known = false;
    NSArray *dirty = info[SCStreamFrameInfoDirtyRects];
    if (dirty != nil)
    {
        known = true;
        for (NSDictionary *entry in dirty)
        {
            CGRect r = CGRectZero;
            if (CGRectMakeWithDictionaryRepresentation((__bridge CFDictionaryRef)entry, &r) && !CGRectIsEmpty(r))
            {
                // Stream pixels to desktop units, rounded outwards (G2).
                const double s = scale;
                const double left = std::floor(r.origin.x / s);
                const double top = std::floor(r.origin.y / s);
                const double right = std::ceil((r.origin.x + r.size.width) / s);
                const double bottom = std::ceil((r.origin.y + r.size.height) / s);
                damage.push_back({static_cast<int32_t>(left) + static_cast<int32_t>(g_display.origin.x),
                                  static_cast<int32_t>(top) + static_cast<int32_t>(g_display.origin.y),
                                  static_cast<int32_t>(right - left), static_cast<int32_t>(bottom - top)});
            }
        }
    }

    CVPixelBufferLockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
    const auto width = static_cast<int32_t>(CVPixelBufferGetWidth(pixels));
    const auto height = static_cast<int32_t>(CVPixelBufferGetHeight(pixels));
    const std::size_t source = CVPixelBufferGetBytesPerRow(pixels);
    const auto *rows = static_cast<const std::uint8_t *>(CVPixelBufferGetBaseAddress(pixels));
    Image image;
    if (rows != nullptr && width > 0 && height > 0)
    {
        image.width = width;
        image.height = height;
        image.stride = width * 4;
        image.pixels.resize(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(height));
        for (int32_t y = 0; y < height; ++y)
        {
            std::memcpy(image.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride),
                        rows + static_cast<std::size_t>(y) * source, static_cast<std::size_t>(image.stride));
        }
    }
    CVPixelBufferUnlockBaseAddress(pixels, kCVPixelBufferLock_ReadOnly);
    if (image.empty())
    {
        return;
    }

    {
        std::lock_guard lock(g_mutex);
        image.originX = static_cast<int32_t>(std::lround(g_display.origin.x));
        image.originY = static_cast<int32_t>(std::lround(g_display.origin.y));
        image.scale = g_scale;
        g_image = std::move(image);
        ++g_sequence;
        if (!known)
        {
            g_damageKnown = false;
            g_damage.clear();
        }
        else if (g_damageKnown || g_sequence == 1)
        {
            if (g_sequence == 1 && damage.empty())
            {
                // The first frame reports nothing dirty; to the reader all of it is new.
                damage.push_back({g_image.originX, g_image.originY, static_cast<int32_t>(std::lround(g_image.width / g_scale)),
                                  static_cast<int32_t>(std::lround(g_image.height / g_scale))});
            }
            g_damageKnown = true;
            g_damage.insert(g_damage.end(), damage.begin(), damage.end());
            if (g_damage.size() > kMaxDamageRects)
            {
                g_damage = {boundingBox(g_damage)}; // over-reporting is allowed (G2)
            }
        }
    }
    g_arrived.notify_all();
}

void release()
{
    std::lock_guard lock(g_mutex);
    g_image = {};
    g_damage.clear();
    g_damageKnown = false;
}
} // namespace
} // namespace Kaiwa::Platform

using namespace Kaiwa::Platform;

@interface KaiwaStreamSink : NSObject <SCStreamOutput, SCStreamDelegate>
@end

@implementation KaiwaStreamSink
- (void)stream:(SCStream *)stream
    didOutputSampleBuffer:(CMSampleBufferRef)sampleBuffer
                   ofType:(SCStreamOutputType)type
{
    if (type == SCStreamOutputTypeScreen)
    {
        keep(sampleBuffer);
    }
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    setError(MacOS::fromNSString(error.localizedDescription));
    std::lock_guard lock(g_mutex);
    if (g_stream == stream)
    {
        g_stream = nil; // the next follow() starts a new one
    }
}
@end

namespace Kaiwa::Platform
{
namespace ScreenStream
{
namespace
{
/// Once this application has a window, put it in the filter (G3). Windows it
/// makes later are covered by excluding the application.
void refreshExclusion()
{
    SCStream *running = nil;
    CGDirectDisplayID id = 0;
    {
        std::lock_guard lock(g_mutex);
        if (g_stream == nil || g_ownExcluded ||
            std::chrono::steady_clock::now() - g_exclusionChecked < std::chrono::milliseconds(300))
        {
            return;
        }
        g_exclusionChecked = std::chrono::steady_clock::now();
        running = g_stream;
        id = g_displayId;
    }
    std::string error;
    SCShareableContent *content = shareableContent(error);
    if (content == nil)
    {
        return;
    }
    SCDisplay *display = nil;
    for (SCDisplay *candidate in content.displays)
    {
        if (candidate.displayID == id)
        {
            display = candidate;
        }
    }
    bool excluded = false;
    SCContentFilter *filter = display != nil ? filterFor(content, display, excluded) : nil;
    if (filter == nil || !excluded)
    {
        return;
    }
    if (blocking(
            [&](void (^done)(NSError *)) {
                [running updateContentFilter:filter completionHandler:done];
            },
            error, "leave this application out"))
    {
        std::lock_guard lock(g_mutex);
        g_ownExcluded = true;
        g_image = {};
        g_damage.clear();
        g_damageKnown = false; // what was seen with our own windows in it is not the page
        LOG_INFO("ScreenStream: this application is now left out of the stream\n");
    }
}
} // namespace

bool follow(Point point)
{
    if (!CGPreflightScreenCaptureAccess())
    {
        setError(std::string("Screen Recording is not allowed for KaiwaLens (") + kWhereToGrant + ")");
        return false;
    }
    const CGPoint at = CGPointMake(point.x, point.y);
    {
        std::lock_guard lock(g_mutex);
        if (g_stream != nil && CGRectContainsPoint(g_display, at))
        {
            return true;
        }
    }

    std::string error;
    SCShareableContent *content = shareableContent(error);
    if (content == nil)
    {
        setError(error);
        return false;
    }
    SCDisplay *display = nil;
    for (SCDisplay *candidate in content.displays)
    {
        if (CGRectContainsPoint(candidate.frame, at))
        {
            display = candidate;
            break;
        }
    }
    if (display == nil)
    {
        setError("the point lies on no display");
        return false;
    }
    bool excluded = false;
    SCContentFilter *filter = filterFor(content, display, excluded);
    const float scale = pixelsPerPoint(filter);
    SCStreamConfiguration *config = configFor(display, scale);

    SCStream *running = nil;
    {
        std::lock_guard lock(g_mutex);
        running = g_stream;
    }
    if (running != nil)
    {
        // The pointer crossed to another display (D4).
        const bool changed = blocking(
            [&](void (^done)(NSError *)) {
                [running updateContentFilter:filter completionHandler:done];
            },
            error, "switch display") &&
                             blocking(
                                 [&](void (^done)(NSError *)) {
                                     [running updateConfiguration:config completionHandler:done];
                                 },
                                 error, "resize the stream");
        if (!changed)
        {
            setError(error);
            return false;
        }
        std::lock_guard lock(g_mutex);
        g_display = display.frame;
        g_displayId = display.displayID;
        g_scale = scale;
        g_ownExcluded = excluded;
        g_exclusionChecked = std::chrono::steady_clock::now();
        g_image = {};
        g_damage.clear();
        g_damageKnown = false;
        LOG_INFO("ScreenStream: following display {}\n", display.displayID);
        return true;
    }

    if (g_sink == nil)
    {
        g_sink = [[KaiwaStreamSink alloc] init];
    }
    SCStream *stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:g_sink];
    NSError *added = nil;
    if (![stream addStreamOutput:g_sink
                            type:SCStreamOutputTypeScreen
              sampleHandlerQueue:dispatch_queue_create("kaiwa.screen-stream", DISPATCH_QUEUE_SERIAL)
                           error:&added])
    {
        setError(added != nil ? MacOS::fromNSString(added.localizedDescription) : "the stream took no output");
        return false;
    }
    {
        std::lock_guard lock(g_mutex);
        g_display = display.frame;
        g_displayId = display.displayID;
        g_scale = scale;
        g_ownExcluded = excluded;
        g_exclusionChecked = std::chrono::steady_clock::now();
        g_image = {};
        g_damage.clear();
        g_damageKnown = false;
    }
    const bool started = blocking(
        [&](void (^done)(NSError *)) {
            [stream startCaptureWithCompletionHandler:done];
        },
        error, "start");
    if (!started)
    {
        setError(error);
        return false;
    }
    {
        std::lock_guard lock(g_mutex);
        g_stream = stream;
        g_lastError.clear();
    }
    LOG_INFO("ScreenStream: started on display {}\n", display.displayID);
    return true;
}

std::optional<Frame> next(uint64_t after, std::chrono::milliseconds wait)
{
    refreshExclusion();
    std::unique_lock lock(g_mutex);
    g_arrived.wait_for(lock, wait, [&] { return g_sequence > after || g_stream == nil; });
    if (g_stream == nil || g_sequence <= after || g_image.empty())
    {
        return std::nullopt;
    }
    Frame frame;
    frame.image = std::move(g_image);
    g_image = {};
    frame.sequence = g_sequence;
    if (g_damageKnown)
    {
        frame.damage = std::move(g_damage);
    }
    g_damage.clear();
    g_damageKnown = true; // what comes next is measured from here
    return frame;
}

void stop()
{
    SCStream *running = nil;
    {
        std::lock_guard lock(g_mutex);
        running = g_stream;
        g_stream = nil;
    }
    if (running != nil)
    {
        std::string error;
        blocking(
            [&](void (^done)(NSError *)) {
                [running stopCaptureWithCompletionHandler:done];
            },
            error, "stop");
    }
    release();
    g_arrived.notify_all();
    LOG_INFO("ScreenStream: stopped\n");
}

ServiceState state()
{
    return CGPreflightScreenCaptureAccess() ? ServiceState::Ready : ServiceState::Refused;
}

std::string lastError()
{
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

bool permitted()
{
    return CGPreflightScreenCaptureAccess();
}

void askPermission()
{
    const bool granted = CGRequestScreenCaptureAccess();
    LOG_INFO("ScreenStream: Screen Recording asked for: {}\n", granted ? "granted" : "not granted yet");
}

std::vector<Rect> followableMonitors()
{
    std::vector<Rect> monitors;
    uint32_t count = 0;
    CGDirectDisplayID ids[16];
    if (CGGetActiveDisplayList(16, ids, &count) == kCGErrorSuccess)
    {
        for (uint32_t i = 0; i < count; ++i)
        {
            const CGRect b = CGDisplayBounds(ids[i]);
            monitors.push_back({static_cast<int32_t>(b.origin.x), static_cast<int32_t>(b.origin.y),
                                static_cast<int32_t>(b.size.width), static_cast<int32_t>(b.size.height)});
        }
    }
    return monitors;
}
} // namespace ScreenStream

} // namespace Kaiwa::Platform
