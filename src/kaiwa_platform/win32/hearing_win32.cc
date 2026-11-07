/// @file hearing_win32.cc
/// @brief Hearing one application on Windows (spec 065, W3, research R5):
/// WASAPI process loopback, which plays back to us what one process tree
/// plays, and nothing else.
///
/// - The application is found from the window under the region's centre:
///   the top-level windows front to back, the first visible one that is not
///   ours, not a click-through overlay, not on another virtual desktop and
///   not the desktop itself.
/// - Its sound comes from ActivateAudioInterfaceAsync on the virtual device
///   "VAD\Process_Loopback" with PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE:
///   a browser plays its sound from a child process, not from the one that
///   owns the window. No permission is asked for.
/// - Windows is asked for 16 kHz mono 16-bit directly (AUTOCONVERTPCM). When
///   it refuses, 48 kHz float stereo is taken and mixed and resampled here
///   (Audio::Resampler, linear), and the log says so.
/// - A Windows without process loopback (before Windows 10 2004, or one
///   that refuses the activation) is hearing.unsupported. There is no
///   fallback to the whole machine's sound: that is not this application's.
/// - Capture runs on a thread of its own, woken by WASAPI's event; stop()
///   joins it, so no sample reaches the sink after it returns.
///
/// Measured 2026-10-13 on Windows 10 22H2 (19045): two processes playing
/// 440 Hz and 1000 Hz at once, each heard alone with the other 91 dB down,
/// at 16 kHz mono straight from Windows (specs/065-speech-subtitles/results/
/// hearing.md).

// The process-loopback declarations (audioclientactivationparams.h) are
// behind NTDDI_WIN10_FE, and the project's _WIN32_WINNT 0x0A00 alone means
// plain Windows 10. Raised for this file only, before any Windows header:
// it makes the declarations visible, nothing more. An older Windows refuses
// the activation at run time, which is then hearing.unsupported.
#ifndef NTDDI_VERSION
#define NTDDI_VERSION 0x0A00000A // NTDDI_WIN10_FE, Windows 10 20348
#endif

#include "kaiwa/platform/hearing.hh"
#include "../common/hearing_audio.hh"
#include "win32_internal.hh"

#include <audioclient.h>
#include <audioclientactivationparams.h>
#include <dwmapi.h>
#include <mmdeviceapi.h>
#include <propidl.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <future>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "logger/log.hpp"

namespace Kaiwa::Platform::Hearing
{

namespace
{
/// Told when the asynchronous activation has finished. Agile, as Windows
/// requires: it may be called on any thread.
class Activation final : public IActivateAudioInterfaceCompletionHandler, public IAgileObject
{
  public:
    Activation() : done_(CreateEventW(nullptr, TRUE, FALSE, nullptr))
    {
    }
    Activation(const Activation &) = delete;
    Activation &operator=(const Activation &) = delete;

    HANDLE done() const
    {
        return done_;
    }

    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void **out) override
    {
        if (out == nullptr)
        {
            return E_POINTER;
        }
        if (riid == __uuidof(IUnknown) || riid == __uuidof(IActivateAudioInterfaceCompletionHandler))
        {
            *out = static_cast<IActivateAudioInterfaceCompletionHandler *>(this);
        }
        else if (riid == __uuidof(IAgileObject))
        {
            *out = static_cast<IAgileObject *>(this);
        }
        else
        {
            *out = nullptr;
            return E_NOINTERFACE;
        }
        AddRef();
        return S_OK;
    }
    ULONG STDMETHODCALLTYPE AddRef() override
    {
        return ++references_;
    }
    ULONG STDMETHODCALLTYPE Release() override
    {
        const ULONG left = --references_;
        if (left == 0)
        {
            delete this;
        }
        return left;
    }
    HRESULT STDMETHODCALLTYPE ActivateCompleted(IActivateAudioInterfaceAsyncOperation *) override
    {
        SetEvent(done_);
        return S_OK;
    }

  private:
    ~Activation()
    {
        CloseHandle(done_);
    }
    HANDLE done_;
    std::atomic<ULONG> references_{1};
};

/// Releases a COM pointer when it goes.
template <typename T> struct Com
{
    T *p = nullptr;
    Com() = default;
    Com(const Com &) = delete;
    Com &operator=(const Com &) = delete;
    ~Com()
    {
        if (p != nullptr)
        {
            p->Release();
        }
    }
    T *operator->() const
    {
        return p;
    }
};

std::string hex(HRESULT hr)
{
    char text[16];
    std::snprintf(text, sizeof(text), "0x%08lX", static_cast<unsigned long>(hr));
    return text;
}

/// A failure to activate that means "this Windows cannot hear one process":
/// the call or the virtual device is not there, or the parameters are not
/// understood.
bool meansUnsupported(HRESULT hr)
{
    return hr == E_NOTIMPL || hr == E_INVALIDARG || hr == REGDB_E_CLASSNOTREG || hr == E_NOINTERFACE ||
           hr == HRESULT_FROM_WIN32(ERROR_NOT_FOUND) || hr == HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);
}

/// One activated loopback client for @p process, or why not.
HRESULT activate(DWORD process, IAudioClient **client)
{
    *client = nullptr;
    AUDIOCLIENT_ACTIVATION_PARAMS params = {};
    params.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK;
    params.ProcessLoopbackParams.TargetProcessId = process;
    params.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE;
    PROPVARIANT variant = {};
    variant.vt = VT_BLOB;
    variant.blob.cbSize = sizeof(params);
    variant.blob.pBlobData = reinterpret_cast<BYTE *>(&params);
    auto *handler = new Activation();
    Com<IActivateAudioInterfaceAsyncOperation> operation;
    HRESULT hr = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, __uuidof(IAudioClient), &variant,
                                             handler, &operation.p);
    if (SUCCEEDED(hr) && WaitForSingleObject(handler->done(), 5000) != WAIT_OBJECT_0)
    {
        hr = HRESULT_FROM_WIN32(ERROR_TIMEOUT);
    }
    if (SUCCEEDED(hr))
    {
        HRESULT activated = E_FAIL;
        Com<IUnknown> unknown;
        hr = operation->GetActivateResult(&activated, &unknown.p);
        if (SUCCEEDED(hr))
        {
            hr = activated;
        }
        if (SUCCEEDED(hr) && unknown.p != nullptr)
        {
            hr = unknown->QueryInterface(__uuidof(IAudioClient), reinterpret_cast<void **>(client));
        }
    }
    handler->Release();
    return hr;
}

/// What the service holds while it hears.
struct Session
{
    std::thread thread;
    HANDLE stopEvent = nullptr;
    std::atomic<bool> running{false};
};

std::mutex g_mutex;
std::unique_ptr<Session> g_session;
std::string g_lastError;

bool fail(const char *key, const std::string &detail)
{
    LOG_INFO("Hearing: {} ({})\n", key, detail);
    std::lock_guard lock(g_mutex);
    g_lastError = key;
    return false;
}

/// The thread: activate, start, then hand over what arrives until told to
/// stop. @p ready is told once, as soon as the start has worked or failed.
void capture(DWORD process, Sink sink, Session *session, std::promise<std::pair<const char *, std::string>> ready)
{
    const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
    bool told = false;
    const auto tell = [&](const char *key, std::string detail)
    {
        if (!told)
        {
            told = true;
            ready.set_value({key, std::move(detail)});
        }
    };

    constexpr DWORD kFlags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                             AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
    constexpr REFERENCE_TIME kBuffer = 1000000; // 100 ms, in 100 ns units
    // What the sink wants, if Windows will convert to it; else what it
    // always gives a loopback, converted here.
    WAVEFORMATEX direct = {WAVE_FORMAT_PCM, 1, 16000, 16000 * 2, 2, 16, 0};
    WAVEFORMATEX wide = {WAVE_FORMAT_IEEE_FLOAT, 2, 48000, 48000 * 8, 8, 32, 0};

    Com<IAudioClient> client;
    HRESULT hr = activate(process, &client.p);
    bool converting = false;
    if (SUCCEEDED(hr))
    {
        hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, kBuffer, 0, &direct, nullptr);
        if (FAILED(hr))
        {
            // A client whose Initialize failed is not tried again: a new one.
            LOG_INFO("Hearing: 16 kHz mono refused ({}); taking 48 kHz stereo and converting\n", hex(hr));
            client.p->Release();
            client.p = nullptr;
            hr = activate(process, &client.p);
            if (SUCCEEDED(hr))
            {
                hr = client->Initialize(AUDCLNT_SHAREMODE_SHARED, kFlags, kBuffer, 0, &wide, nullptr);
                converting = SUCCEEDED(hr);
            }
        }
    }
    Com<IAudioCaptureClient> captureClient;
    HANDLE sampleEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (SUCCEEDED(hr))
    {
        hr = client->GetService(__uuidof(IAudioCaptureClient), reinterpret_cast<void **>(&captureClient.p));
    }
    if (SUCCEEDED(hr))
    {
        hr = client->SetEventHandle(sampleEvent);
    }
    if (SUCCEEDED(hr))
    {
        hr = client->Start();
    }
    if (FAILED(hr))
    {
        tell(meansUnsupported(hr) ? "hearing.unsupported" : "hearing.failed", "process loopback: " + hex(hr));
        CloseHandle(sampleEvent);
        if (SUCCEEDED(com))
        {
            CoUninitialize();
        }
        return;
    }
    session->running = true;
    tell(nullptr, converting ? "48 kHz stereo float, mixed and resampled to 16 kHz here" : "16 kHz mono 16-bit");

    Audio::Resampler resampler(48000, 16000);
    const HANDLE waits[2] = {session->stopEvent, sampleEvent};
    while (true)
    {
        // Two seconds without a packet is a quiet application, not an end.
        const DWORD woke = WaitForMultipleObjects(2, waits, FALSE, 2000);
        if (woke == WAIT_OBJECT_0)
        {
            break;
        }
        UINT32 packet = 0;
        while ((hr = captureClient->GetNextPacketSize(&packet)) == S_OK && packet > 0)
        {
            BYTE *data = nullptr;
            UINT32 frames = 0;
            DWORD flags = 0;
            if (FAILED(hr = captureClient->GetBuffer(&data, &frames, &flags, nullptr, nullptr)))
            {
                break;
            }
            const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0;
            std::vector<std::int16_t> mono;
            if (converting)
            {
                std::vector<float> zeros;
                const float *samples = reinterpret_cast<const float *>(data);
                if (silent)
                {
                    zeros.assign(static_cast<std::size_t>(frames) * 2, 0.0f);
                    samples = zeros.data();
                }
                const auto mixed = Audio::mixInterleaved(samples, frames, 2);
                mono = resampler.feed(mixed.data(), mixed.size());
            }
            else if (silent)
            {
                mono.assign(frames, 0);
            }
            else
            {
                const auto *samples = reinterpret_cast<const std::int16_t *>(data);
                mono.assign(samples, samples + frames);
            }
            captureClient->ReleaseBuffer(frames);
            if (!mono.empty() && sink)
            {
                sink(std::span<const std::int16_t>(mono), 16000);
            }
        }
        if (FAILED(hr))
        {
            // The device went (AUDCLNT_E_DEVICE_INVALIDATED) or the stream
            // broke: said once, and hearing ends until Watch starts it again.
            LOG_INFO("Hearing: the stream ended ({})\n", hex(hr));
            break;
        }
    }
    if (converting && sink)
    {
        const auto tail = resampler.flush();
        if (!tail.empty())
        {
            sink(std::span<const std::int16_t>(tail), 16000);
        }
    }
    session->running = false;
    client->Stop();
    CloseHandle(sampleEvent);
    if (SUCCEEDED(com))
    {
        CoUninitialize();
    }
}

/// The window under @p point that belongs to another application.
struct WindowSearch
{
    POINT point = {};
    DWORD self = 0;
    DWORD process = 0;
};

BOOL CALLBACK considerWindow(HWND window, LPARAM parameter)
{
    auto &search = *reinterpret_cast<WindowSearch *>(parameter);
    if (!IsWindowVisible(window) || IsIconic(window))
    {
        return TRUE;
    }
    const LONG_PTR ex = GetWindowLongPtrW(window, GWL_EXSTYLE);
    if ((ex & WS_EX_TRANSPARENT) != 0 && (ex & WS_EX_LAYERED) != 0)
    {
        return TRUE; // a click-through overlay, ours or another's: it plays nothing of what is under it
    }
    BOOL cloaked = FALSE;
    if (SUCCEEDED(DwmGetWindowAttribute(window, DWMWA_CLOAKED, &cloaked, sizeof(cloaked))) && cloaked)
    {
        return TRUE; // on another virtual desktop, or a suspended store app
    }
    wchar_t className[32] = {};
    GetClassNameW(window, className, 32);
    const std::wstring_view kind(className);
    if (kind == L"Progman" || kind == L"WorkerW" || kind == L"Shell_TrayWnd" || kind == L"Shell_SecondaryTrayWnd")
    {
        return TRUE; // the desktop and the taskbar are not an application playing sound
    }
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    RECT bounds = {};
    if (process == 0 || process == search.self || !GetWindowRect(window, &bounds) || !PtInRect(&bounds, search.point))
    {
        return TRUE;
    }
    search.process = process;
    return FALSE;
}

std::string processName(DWORD process)
{
    HANDLE handle = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, process);
    if (handle == nullptr)
    {
        return {};
    }
    std::wstring path(MAX_PATH, L'\0');
    DWORD length = static_cast<DWORD>(path.size());
    const bool named = QueryFullProcessImageNameW(handle, 0, path.data(), &length) != FALSE;
    CloseHandle(handle);
    if (!named)
    {
        return {};
    }
    path.resize(length);
    return Win32::narrow(std::filesystem::path(path).stem().wstring());
}
} // namespace

Source sourceAt(const Rect &region)
{
    if (region.empty())
    {
        return {};
    }
    WindowSearch search;
    search.point = {static_cast<LONG>(region.x + region.width / 2), static_cast<LONG>(region.y + region.height / 2)};
    search.self = GetCurrentProcessId();
    EnumWindows(considerWindow, reinterpret_cast<LPARAM>(&search)); // front to back
    if (search.process == 0)
    {
        return {};
    }
    return {search.process, processName(search.process)};
}

bool start(const Source &source, Sink sink)
{
    stop();
    if (source.process == 0 || source.process == GetCurrentProcessId())
    {
        return fail("hearing.no_application", "no application was given");
    }
    auto session = std::make_unique<Session>();
    session->stopEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::promise<std::pair<const char *, std::string>> ready;
    auto told = ready.get_future();
    session->thread =
        std::thread(capture, static_cast<DWORD>(source.process), std::move(sink), session.get(), std::move(ready));
    if (told.wait_for(std::chrono::seconds(10)) != std::future_status::ready)
    {
        // Activation is given 5 s; this is the thread stuck past it.
        SetEvent(session->stopEvent);
        session->thread.detach(); // it holds nothing of ours but the session, which it outlives
        session.release();
        return fail("hearing.failed", "the audio service did not answer within 10 s");
    }
    const auto [key, detail] = told.get();
    if (key != nullptr)
    {
        session->thread.join();
        CloseHandle(session->stopEvent);
        return fail(key, detail);
    }
    LOG_INFO("Hearing: {} (pid {}), {}\n", source.name, source.process, detail);
    std::lock_guard lock(g_mutex);
    g_session = std::move(session);
    g_lastError.clear();
    return true;
}

void stop()
{
    std::unique_ptr<Session> session;
    {
        std::lock_guard lock(g_mutex);
        session = std::move(g_session);
    }
    if (session == nullptr)
    {
        return;
    }
    SetEvent(session->stopEvent);
    if (session->thread.joinable())
    {
        session->thread.join(); // after this no sample reaches the sink
    }
    CloseHandle(session->stopEvent);
}

bool hearing()
{
    std::lock_guard lock(g_mutex);
    return g_session != nullptr && g_session->running;
}

ServiceState state()
{
    // Whether this Windows can is known only by trying; start() says so.
    return ServiceState::Ready;
}

std::string lastError()
{
    std::lock_guard lock(g_mutex);
    return g_lastError;
}

bool permitted()
{
    return true; // process loopback asks no permission
}

void askPermission()
{
}

} // namespace Kaiwa::Platform::Hearing
