/// @file capture_win32.cc
/// @brief Reading the screen on Windows: BitBlt from the desktop DC, read
/// back as a top-down 32-bit DIB - moved from kaiwa_app's takeScreenshot
/// (window.cc) and hbitmapToMat (ocr/image_utils.cc), which did these two
/// halves with an HBITMAP passed between them (spec 026 T015).

#include "kaiwa/platform/capture.hh"
#include "win32_internal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <mutex>

namespace Kaiwa::Platform::ScreenCapture
{

namespace
{
std::mutex g_errorMutex;
std::string g_lastError;

Image fail(const std::string &why)
{
    LOG_ERROR("ScreenCapture: {}\n", why);
    std::lock_guard<std::mutex> lock(g_errorMutex);
    g_lastError = why;
    return {};
}
} // namespace

Image grab(const Rect &area)
{
    if (area.empty())
    {
        return fail("an empty area was asked for");
    }

    HDC screen = GetDC(nullptr);
    if (screen == nullptr)
    {
        return fail("GetDC failed");
    }
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateCompatibleBitmap(screen, area.width, area.height);
    HGDIOBJ previous = SelectObject(memory, bitmap);
    const BOOL copied = BitBlt(memory, 0, 0, area.width, area.height, screen, area.x, area.y, SRCCOPY);
    SelectObject(memory, previous);
    DeleteDC(memory);

    Image image;
    if (copied)
    {
        BITMAPINFOHEADER header{};
        header.biSize = sizeof(header);
        header.biWidth = area.width;
        header.biHeight = -area.height; // top-down
        header.biPlanes = 1;
        header.biBitCount = 32; // BGRA
        header.biCompression = BI_RGB;

        image.width = area.width;
        image.height = area.height;
        image.stride = area.width * 4;
        image.pixels.resize(static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(area.height));
        image.originX = area.x;
        image.originY = area.y;
        const int32_t lines = GetDIBits(screen, bitmap, 0, static_cast<UINT>(area.height), image.pixels.data(),
                                        reinterpret_cast<BITMAPINFO *>(&header), DIB_RGB_COLORS);
        if (lines == 0)
        {
            image = Image{};
        }
    }
    DeleteObject(bitmap);
    ReleaseDC(nullptr, screen);

    if (!copied)
    {
        return fail("BitBlt failed (error " + std::to_string(GetLastError()) + ")");
    }
    if (image.empty())
    {
        return fail("GetDIBits returned 0 lines");
    }
    return image;
}

std::string lastError()
{
    std::lock_guard<std::mutex> lock(g_errorMutex);
    return g_lastError;
}

ServiceState state()
{
    return ServiceState::Ready;
}

bool permitted()
{
    return true; // Windows guards no screen reads
}

void askPermission()
{
}

} // namespace Kaiwa::Platform::ScreenCapture
