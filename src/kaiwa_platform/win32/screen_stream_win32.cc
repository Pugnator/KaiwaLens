/// @file screen_stream_win32.cc
/// @brief The screen as a stream of changes on Windows: Desktop Duplication
/// (spec 067 T010, contracts/screen-stream.md, research R1).
///
/// The duplication answers only when the desktop changed, and says where
/// (dirty rects) and what moved as a block (move rects), so a still screen
/// costs one timed-out wait (G1). Windows that excluded themselves from
/// capture are absent from the picture (G3). The picture is the output's own
/// pixels, one per desktop unit like ScreenCapture::grab (G4).
///
/// Everything below runs on the caller's thread under one lock: the stream
/// loop calls next(), the session thread calls follow() and stop().

#include "kaiwa/platform/screen_stream.hh"
#include "win32_internal.hh"

#include "logger/log.hpp"

#include <d3d11.h>
#include <dxgi1_2.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstring>
#include <mutex>
#include <thread>

namespace Kaiwa::Platform::ScreenStream
{

namespace
{
using Microsoft::WRL::ComPtr;

struct Duplication
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGIOutputDuplication> duplication;
    ComPtr<ID3D11Texture2D> staging;
    Rect desktop; ///< the output's rectangle in desktop units
    uint32_t width = 0;
    uint32_t height = 0;
};

std::mutex g_mutex;
Duplication g_dup;
bool g_open = false;
uint64_t g_sequence = 0;
ServiceState g_state = ServiceState::Unavailable;
std::string g_lastError;

Rect toRect(const RECT &r)
{
    return Rect{r.left, r.top, r.right - r.left, r.bottom - r.top};
}

bool contains(const Rect &r, Point p)
{
    return p.x >= r.x && p.x < r.x + r.width && p.y >= r.y && p.y < r.y + r.height;
}

bool fail(const std::string &why, ServiceState state = ServiceState::Unavailable)
{
    if (why != g_lastError)
    {
        LOG_ERROR("ScreenStream: {}\n", why);
    }
    g_lastError = why;
    g_state = state;
    return false;
}

void release()
{
    g_dup = Duplication{};
    g_open = false;
}

/// Opens a duplication of the output that contains @p point.
bool open(Point point)
{
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        return fail("The screen cannot be read: no graphics factory.");
    }
    for (UINT a = 0;; ++a)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        for (UINT o = 0;; ++o)
        {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND)
            {
                break;
            }
            DXGI_OUTPUT_DESC desc{};
            if (FAILED(output->GetDesc(&desc)) || !desc.AttachedToDesktop)
            {
                continue;
            }
            const Rect area = toRect(desc.DesktopCoordinates);
            if (!contains(area, point))
            {
                continue;
            }
            if (desc.Rotation != DXGI_MODE_ROTATION_IDENTITY && desc.Rotation != DXGI_MODE_ROTATION_UNSPECIFIED)
            {
                return fail("This screen is rotated, and cannot be read yet.");
            }

            Duplication d;
            d.desktop = area;
            D3D_FEATURE_LEVEL level{};
            const HRESULT created = D3D11CreateDevice(adapter.Get(), D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, nullptr, 0,
                                                      D3D11_SDK_VERSION, &d.device, &level, &d.context);
            if (FAILED(created))
            {
                return fail("The screen cannot be read: no graphics device.");
            }
            ComPtr<IDXGIOutput1> output1;
            if (FAILED(output.As(&output1)))
            {
                return fail("The screen cannot be read on this system.");
            }
            const HRESULT dup = output1->DuplicateOutput(d.device.Get(), &d.duplication);
            if (FAILED(dup))
            {
                // E_ACCESSDENIED: the secure desktop is up (lock, UAC). Not an
                // error to show: the stream comes back by itself (G5).
                if (dup == E_ACCESSDENIED || dup == DXGI_ERROR_ACCESS_LOST)
                {
                    return fail("The screen is not readable right now.", ServiceState::Ready);
                }
                return fail("The screen cannot be read (error " + std::to_string(static_cast<uint32_t>(dup)) + ").");
            }
            DXGI_OUTDUPL_DESC dd{};
            d.duplication->GetDesc(&dd);
            d.width = dd.ModeDesc.Width;
            d.height = dd.ModeDesc.Height;

            D3D11_TEXTURE2D_DESC td{};
            td.Width = d.width;
            td.Height = d.height;
            td.MipLevels = 1;
            td.ArraySize = 1;
            td.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
            td.SampleDesc.Count = 1;
            td.Usage = D3D11_USAGE_STAGING;
            td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            if (FAILED(d.device->CreateTexture2D(&td, nullptr, &d.staging)))
            {
                return fail("The screen cannot be read: no room for a picture.");
            }
            g_dup = std::move(d);
            g_open = true;
            g_state = ServiceState::Ready;
            g_lastError.clear();
            return true;
        }
    }
    return fail("No screen at that position.");
}

/// Dirty and move rectangles of the frame just acquired, in desktop units.
void readMetadata(Frame &frame, UINT totalBytes)
{
    if (totalBytes == 0)
    {
        return;
    }
    std::vector<std::uint8_t> buffer(totalBytes);

    UINT moveBytes = 0;
    auto *moves = reinterpret_cast<DXGI_OUTDUPL_MOVE_RECT *>(buffer.data());
    if (SUCCEEDED(g_dup.duplication->GetFrameMoveRects(totalBytes, moves, &moveBytes)))
    {
        const UINT count = moveBytes / sizeof(DXGI_OUTDUPL_MOVE_RECT);
        for (UINT i = 0; i < count; ++i)
        {
            const RECT &to = moves[i].DestinationRect;
            Move m;
            m.source = Rect{g_dup.desktop.x + moves[i].SourcePoint.x, g_dup.desktop.y + moves[i].SourcePoint.y,
                            to.right - to.left, to.bottom - to.top};
            m.dx = (g_dup.desktop.x + to.left) - m.source.x;
            m.dy = (g_dup.desktop.y + to.top) - m.source.y;
            frame.moves.push_back(m);
        }
    }

    UINT dirtyBytes = 0;
    auto *dirty = reinterpret_cast<RECT *>(buffer.data());
    std::vector<Rect> rects;
    if (SUCCEEDED(g_dup.duplication->GetFrameDirtyRects(totalBytes, dirty, &dirtyBytes)))
    {
        const UINT count = dirtyBytes / sizeof(RECT);
        for (UINT i = 0; i < count; ++i)
        {
            rects.push_back(Rect{g_dup.desktop.x + dirty[i].left, g_dup.desktop.y + dirty[i].top,
                                 dirty[i].right - dirty[i].left, dirty[i].bottom - dirty[i].top});
        }
        // A move changes its destination too: the caller compares inside damage.
        for (const Move &m : frame.moves)
        {
            rects.push_back(Rect{m.source.x + m.dx, m.source.y + m.dy, m.source.width, m.source.height});
        }
        frame.damage = std::move(rects);
    }
}
} // namespace

bool follow(Point point)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (g_open && contains(g_dup.desktop, point))
    {
        return true;
    }
    release();
    return open(point);
}

std::optional<Frame> next(uint64_t after, std::chrono::milliseconds wait)
{
    std::lock_guard<std::mutex> lock(g_mutex);
    if (!g_open)
    {
        // Not following, or the secure desktop took the output: wait out the
        // time asked for rather than spin, and let follow() retry.
        std::this_thread::sleep_for(std::min(wait, std::chrono::milliseconds(100)));
        return std::nullopt;
    }

    DXGI_OUTDUPL_FRAME_INFO info{};
    ComPtr<IDXGIResource> resource;
    const HRESULT got = g_dup.duplication->AcquireNextFrame(static_cast<UINT>(wait.count()), &info, &resource);
    if (got == DXGI_ERROR_WAIT_TIMEOUT)
    {
        return std::nullopt; // G1: nothing changed
    }
    if (got == DXGI_ERROR_ACCESS_LOST)
    {
        // A mode change, a lock, a UAC prompt: recreate on the next follow().
        const Rect area = g_dup.desktop;
        release();
        open(Point{area.x, area.y});
        return std::nullopt;
    }
    if (FAILED(got))
    {
        fail("The screen stopped being readable (error " + std::to_string(static_cast<uint32_t>(got)) + ").");
        release();
        return std::nullopt;
    }

    std::optional<Frame> result;
    // LastPresentTime 0: only the pointer moved. The picture holds no pointer.
    if (info.LastPresentTime.QuadPart != 0)
    {
        ComPtr<ID3D11Texture2D> texture;
        if (SUCCEEDED(resource.As(&texture)))
        {
            g_dup.context->CopyResource(g_dup.staging.Get(), texture.Get());
            D3D11_MAPPED_SUBRESOURCE mapped{};
            if (SUCCEEDED(g_dup.context->Map(g_dup.staging.Get(), 0, D3D11_MAP_READ, 0, &mapped)))
            {
                Frame frame;
                frame.image.width = static_cast<int32_t>(g_dup.width);
                frame.image.height = static_cast<int32_t>(g_dup.height);
                frame.image.stride = frame.image.width * 4;
                frame.image.originX = g_dup.desktop.x;
                frame.image.originY = g_dup.desktop.y;
                frame.image.scale = 1.0f;
                frame.image.pixels.resize(static_cast<std::size_t>(frame.image.stride) * g_dup.height);
                for (uint32_t row = 0; row < g_dup.height; ++row)
                {
                    std::memcpy(frame.image.pixels.data() + static_cast<std::size_t>(row) * frame.image.stride,
                                static_cast<const std::uint8_t *>(mapped.pData) +
                                    static_cast<std::size_t>(row) * mapped.RowPitch,
                                static_cast<std::size_t>(frame.image.stride));
                }
                g_dup.context->Unmap(g_dup.staging.Get(), 0);
                readMetadata(frame, info.TotalMetadataBufferSize);
                frame.sequence = ++g_sequence;
                if (frame.sequence > after)
                {
                    result = std::move(frame);
                }
            }
        }
    }
    g_dup.duplication->ReleaseFrame();
    return result;
}

void stop()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    release();
    g_state = ServiceState::Unavailable;
    g_lastError.clear();
}

ServiceState state()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_state;
}

std::string lastError()
{
    std::lock_guard<std::mutex> lock(g_mutex);
    return g_lastError;
}

bool permitted()
{
    return true; // Windows guards no screen reads
}

void askPermission()
{
}

std::vector<Rect> followableMonitors()
{
    std::vector<Rect> monitors;
    ComPtr<IDXGIFactory1> factory;
    if (FAILED(CreateDXGIFactory1(IID_PPV_ARGS(&factory))))
    {
        return monitors;
    }
    for (UINT a = 0;; ++a)
    {
        ComPtr<IDXGIAdapter1> adapter;
        if (factory->EnumAdapters1(a, &adapter) == DXGI_ERROR_NOT_FOUND)
        {
            break;
        }
        for (UINT o = 0;; ++o)
        {
            ComPtr<IDXGIOutput> output;
            if (adapter->EnumOutputs(o, &output) == DXGI_ERROR_NOT_FOUND)
            {
                break;
            }
            DXGI_OUTPUT_DESC desc{};
            if (SUCCEEDED(output->GetDesc(&desc)) && desc.AttachedToDesktop)
            {
                monitors.push_back(toRect(desc.DesktopCoordinates));
            }
        }
    }
    return monitors;
}

} // namespace Kaiwa::Platform::ScreenStream
