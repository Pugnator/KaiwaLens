/// @file hearing_macos.mm
/// @brief Hearing one application on macOS (spec 065, research R5):
/// ScreenCaptureKit's audio, filtered to the one application, at 16 kHz mono
/// so nothing is converted here but the sample type.
///
/// It needs the Screen Recording permission the screen capture already asks
/// for (System Settings, Privacy & Security, Screen & System Audio Recording).
/// The application is found from the window under a screen point, by identity
/// (the window list's owner), and ScreenCaptureKit is then asked for that
/// application's sound alone; this program's own sound is excluded, so the
/// speech helper's or the practice page's voice is never heard back.
/// ScreenCaptureKit wants a display in every filter and delivers video as
/// well; the video is two pixels, once a second, and dropped.

#include "kaiwa/platform/hearing.hh"
#include "../common/hearing_audio.hh"
#include "macos_internal.hh"
#include "macos_strings.hh"

#import <CoreAudio/CoreAudioTypes.h>
#import <CoreGraphics/CoreGraphics.h>
#import <CoreMedia/CoreMedia.h>
#import <ScreenCaptureKit/ScreenCaptureKit.h>

#include <mutex>
#include <vector>
#include <unistd.h>

#include "logger/log.hpp"

namespace
{
using Kaiwa::Platform::Hearing::Sink;
}

@interface KaiwaAudioTap : NSObject <SCStreamOutput, SCStreamDelegate>
- (instancetype)initWithSink:(Sink)sink;
@property(atomic) BOOL stopped;
@end

@implementation KaiwaAudioTap
{
    Sink _sink;
}

- (instancetype)initWithSink:(Sink)sink
{
    if ((self = [super init]))
    {
        _sink = std::move(sink);
    }
    return self;
}

- (void)stream:(SCStream *)stream didOutputSampleBuffer:(CMSampleBufferRef)buffer ofType:(SCStreamOutputType)type
{
    if (type != SCStreamOutputTypeAudio || self.stopped || !CMSampleBufferIsValid(buffer) || !_sink)
    {
        return;
    }
    CMFormatDescriptionRef format = CMSampleBufferGetFormatDescription(buffer);
    const AudioStreamBasicDescription *asbd =
        format != nullptr ? CMAudioFormatDescriptionGetStreamBasicDescription(format) : nullptr;
    if (asbd == nullptr || (asbd->mFormatFlags & kAudioFormatFlagIsFloat) == 0 || asbd->mBitsPerChannel != 32)
    {
        return; // ScreenCaptureKit gives 32-bit float; anything else is not understood
    }
    size_t needed = 0;
    CMBlockBufferRef block = nullptr;
    if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(buffer, &needed, nullptr, 0, nullptr, nullptr, 0,
                                                                &block) != noErr &&
        needed == 0)
    {
        return;
    }
    if (block != nullptr)
    {
        CFRelease(block);
        block = nullptr;
    }
    std::vector<uint8_t> storage(needed);
    auto *list = reinterpret_cast<AudioBufferList *>(storage.data());
    if (CMSampleBufferGetAudioBufferListWithRetainedBlockBuffer(
            buffer, nullptr, list, needed, nullptr, nullptr, kCMSampleBufferFlag_AudioBufferList_Assure16ByteAlignment,
            &block) != noErr)
    {
        return;
    }
    const int channels = static_cast<int>(asbd->mChannelsPerFrame);
    const bool planar = (asbd->mFormatFlags & kAudioFormatFlagIsNonInterleaved) != 0;
    std::vector<int16_t> mono;
    if (planar)
    {
        std::vector<const float *> planes;
        size_t frames = 0;
        for (UInt32 i = 0; i < list->mNumberBuffers && static_cast<int>(i) < channels; ++i)
        {
            planes.push_back(static_cast<const float *>(list->mBuffers[i].mData));
            frames = list->mBuffers[i].mDataByteSize / sizeof(float);
        }
        mono = Kaiwa::Platform::Hearing::Audio::mixPlanar(planes.data(), frames, static_cast<int>(planes.size()));
    }
    else if (list->mNumberBuffers > 0)
    {
        mono = Kaiwa::Platform::Hearing::Audio::mixInterleaved(
            static_cast<const float *>(list->mBuffers[0].mData), list->mBuffers[0].mDataByteSize / sizeof(float) / channels,
            channels);
    }
    if (block != nullptr)
    {
        CFRelease(block);
    }
    if (!mono.empty())
    {
        _sink(std::span<const int16_t>(mono), static_cast<int>(asbd->mSampleRate));
    }
}

- (void)stream:(SCStream *)stream didStopWithError:(NSError *)error
{
    LOG_INFO("Hearing: the stream stopped: {}\n", Kaiwa::Platform::MacOS::fromNSString(error.localizedDescription));
    self.stopped = YES;
}
@end

namespace Kaiwa::Platform::Hearing
{

namespace
{
std::mutex g_mutex;
std::string g_lastError;
SCStream *g_stream = nil;
KaiwaAudioTap *g_tap = nil;
dispatch_queue_t g_queue = nil;

bool fail(const char *key, const std::string &detail)
{
    LOG_INFO("Hearing: {} ({})\n", key, detail);
    std::lock_guard lock(g_mutex);
    g_lastError = key;
    return false;
}
} // namespace

Source sourceAt(const Rect &region)
{
    if (region.empty())
    {
        return {};
    }
    const CGPoint centre = CGPointMake(region.x + region.width / 2.0, region.y + region.height / 2.0);
    // Front to back, as the window server orders them.
    CFArrayRef list =
        CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly | kCGWindowListExcludeDesktopElements, kCGNullWindowID);
    if (list == nullptr)
    {
        return {};
    }
    Source found;
    for (NSDictionary *window in (__bridge NSArray *)list)
    {
        if ([window[(__bridge NSString *)kCGWindowLayer] intValue] != 0 ||
            [window[(__bridge NSString *)kCGWindowAlpha] doubleValue] <= 0.0)
        {
            continue;
        }
        const pid_t pid = [window[(__bridge NSString *)kCGWindowOwnerPID] intValue];
        CGRect bounds = CGRectZero;
        if (pid == getpid() || !CGRectMakeWithDictionaryRepresentation(
                                   (__bridge CFDictionaryRef)window[(__bridge NSString *)kCGWindowBounds], &bounds) ||
            !CGRectContainsPoint(bounds, centre))
        {
            continue;
        }
        found.process = static_cast<std::uint64_t>(pid);
        NSString *owner = window[(__bridge NSString *)kCGWindowOwnerName];
        found.name = owner != nil ? MacOS::fromNSString(owner) : std::string();
        break;
    }
    CFRelease(list);
    return found;
}

bool start(const Source &source, Sink sink)
{
    stop();
    if (source.process == 0)
    {
        return fail("hearing.no_application", "no application was given");
    }
    if (!CGPreflightScreenCaptureAccess())
    {
        return fail("hearing.permission", "Screen Recording is not allowed");
    }

    __block SCShareableContent *content = nil;
    dispatch_semaphore_t listed = dispatch_semaphore_create(0);
    [SCShareableContent getShareableContentExcludingDesktopWindows:NO
                                               onScreenWindowsOnly:YES
                                                 completionHandler:^(SCShareableContent *c, NSError *) {
                                                   content = c;
                                                   dispatch_semaphore_signal(listed);
                                                 }];
    // Called off the main thread (Watch's own); waited for on purpose.
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    if (dispatch_semaphore_wait(listed, dispatch_time(DISPATCH_TIME_NOW, 3 * NSEC_PER_SEC)) != 0 || content == nil ||
        content.displays.count == 0)
    {
        return fail("hearing.failed", "ScreenCaptureKit did not say what can be shared");
    }
    SCRunningApplication *application = nil;
    for (SCRunningApplication *candidate in content.applications)
    {
        if (static_cast<std::uint64_t>(candidate.processID) == source.process)
        {
            application = candidate;
        }
    }
    if (application == nil)
    {
        return fail("hearing.no_application", "the application is not in the shareable list");
    }

    SCContentFilter *filter = [[SCContentFilter alloc] initWithDisplay:content.displays.firstObject
                                                 includingApplications:@[ application ]
                                                      exceptingWindows:@[]];
    SCStreamConfiguration *config = [[SCStreamConfiguration alloc] init];
    config.capturesAudio = YES;
    config.excludesCurrentProcessAudio = YES;
    config.sampleRate = 16000;
    config.channelCount = 1;
    config.width = 2; // a stream carries video too; it is two pixels once a second, and dropped
    config.height = 2;
    config.minimumFrameInterval = CMTimeMake(1, 1);
    config.showsCursor = NO;

    KaiwaAudioTap *tap = [[KaiwaAudioTap alloc] initWithSink:std::move(sink)];
    SCStream *stream = [[SCStream alloc] initWithFilter:filter configuration:config delegate:tap];
    dispatch_queue_t queue = dispatch_queue_create("org.kaiwalens.hearing", DISPATCH_QUEUE_SERIAL);
    NSError *error = nil;
    if (![stream addStreamOutput:tap type:SCStreamOutputTypeAudio sampleHandlerQueue:queue error:&error] ||
        ![stream addStreamOutput:tap type:SCStreamOutputTypeScreen sampleHandlerQueue:queue error:&error])
    {
        return fail("hearing.failed", MacOS::fromNSString(error.localizedDescription));
    }

    __block NSError *startError = nil;
    dispatch_semaphore_t started = dispatch_semaphore_create(0);
    [stream startCaptureWithCompletionHandler:^(NSError *e) {
      startError = e;
      dispatch_semaphore_signal(started);
    }];
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    if (dispatch_semaphore_wait(started, dispatch_time(DISPATCH_TIME_NOW, 5 * NSEC_PER_SEC)) != 0)
    {
        return fail("hearing.failed", "ScreenCaptureKit did not start the stream within 5 s");
    }
    if (startError != nil)
    {
        return fail("hearing.failed", MacOS::fromNSString(startError.localizedDescription));
    }
    std::lock_guard lock(g_mutex);
    g_stream = stream;
    g_tap = tap;
    g_queue = queue;
    g_lastError.clear();
    LOG_INFO("Hearing: {} (pid {}) at 16 kHz mono\n", source.name, source.process);
    return true;
}

void stop()
{
    SCStream *stream = nil;
    KaiwaAudioTap *tap = nil;
    {
        std::lock_guard lock(g_mutex);
        stream = g_stream;
        tap = g_tap;
        g_stream = nil;
        g_tap = nil;
        g_queue = nil;
    }
    if (stream == nil)
    {
        return;
    }
    tap.stopped = YES;
    dispatch_semaphore_t stopped = dispatch_semaphore_create(0);
    [stream stopCaptureWithCompletionHandler:^(NSError *) {
      dispatch_semaphore_signal(stopped);
    }];
    // NOLINTNEXTLINE(clang-analyzer-optin.performance.GCDAntipattern)
    dispatch_semaphore_wait(stopped, dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC));
}

bool hearing()
{
    std::lock_guard lock(g_mutex);
    return g_stream != nil && !g_tap.stopped;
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
    LOG_INFO("Hearing: Screen Recording asked for: {}\n", CGRequestScreenCaptureAccess() ? "granted" : "not granted yet");
}

} // namespace Kaiwa::Platform::Hearing
