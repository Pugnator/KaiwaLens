#include "watch_screenshot.hh"
#include "zlib_length.hh"
#include "metrics/profiler.hh"
#include <algorithm>
#include <cmath>
#include <fstream>
#include <limits>
#include <vector>
#include <zlib.h>

namespace KaiwaUI::WatchScreenshot
{
namespace
{
bool valid(const Kaiwa::Platform::Image &image)
{
    return image.width > 0 && image.height > 0 && image.width <= std::numeric_limits<int>::max() / 4 &&
           image.stride >= image.width * 4 &&
           image.pixels.size() >= static_cast<std::size_t>(image.stride) * static_cast<std::size_t>(image.height) &&
           std::isfinite(image.scale) && image.scale > 0;
}
} // namespace
Kaiwa::Platform::Rect bounds(const Kaiwa::Platform::Rect &region, const Kaiwa::Platform::Image &overlay)
{
    RECORD_CALL();
    if (!valid(overlay))
    {
        return region;
    }
    int left = overlay.width, top = overlay.height, inkRight = -1, inkBottom = -1;
    for (int y = 0; y < overlay.height; ++y)
    {
        for (int x = 0; x < overlay.width; ++x)
        {
            const auto pixel = static_cast<std::size_t>(y) * static_cast<std::size_t>(overlay.stride) +
                               static_cast<std::size_t>(x) * 4;
            if (overlay.pixels[pixel + 3] == 0)
            {
                continue;
            }
            left = std::min(left, x);
            top = std::min(top, y);
            inkRight = std::max(inkRight, x);
            inkBottom = std::max(inkBottom, y);
        }
    }
    if (inkRight < 0)
    {
        return region;
    }
    const int x =
        std::min(region.x, overlay.originX + static_cast<int>(std::floor(static_cast<float>(left) / overlay.scale)));
    const int y =
        std::min(region.y, overlay.originY + static_cast<int>(std::floor(static_cast<float>(top) / overlay.scale)));
    const int right =
        std::max(region.x + region.width,
                 overlay.originX + static_cast<int>(std::ceil(static_cast<float>(inkRight + 1) / overlay.scale)));
    const int bottom =
        std::max(region.y + region.height,
                 overlay.originY + static_cast<int>(std::ceil(static_cast<float>(inkBottom + 1) / overlay.scale)));
    return {x, y, right - x, bottom - y};
}

void composite(Kaiwa::Platform::Image &background, const Kaiwa::Platform::Image &overlay)
{
    RECORD_CALL();
    if (!valid(background) || !valid(overlay))
    {
        return;
    }
    for (int y = 0; y < background.height; ++y)
    {
        const int sy = static_cast<int>(
            std::floor((static_cast<float>(background.originY) + static_cast<float>(y) / background.scale -
                        static_cast<float>(overlay.originY)) *
                       overlay.scale));
        if (sy < 0 || sy >= overlay.height)
        {
            continue;
        }
        for (int x = 0; x < background.width; ++x)
        {
            const int sx = static_cast<int>(
                std::floor((static_cast<float>(background.originX) + static_cast<float>(x) / background.scale -
                            static_cast<float>(overlay.originX)) *
                           overlay.scale));
            if (sx < 0 || sx >= overlay.width)
            {
                continue;
            }
            const auto *src = overlay.pixels.data() +
                              static_cast<std::size_t>(sy) * static_cast<std::size_t>(overlay.stride) +
                              static_cast<std::size_t>(sx) * 4;
            auto *dst = background.pixels.data() +
                        static_cast<std::size_t>(y) * static_cast<std::size_t>(background.stride) +
                        static_cast<std::size_t>(x) * 4;
            for (int c = 0; c < 3; ++c)
            {
                dst[c] = static_cast<std::uint8_t>(
                    std::min(255u, static_cast<unsigned>(src[c]) +
                                       (static_cast<unsigned>(dst[c]) * (255u - src[3]) + 127u) / 255u));
            }
            dst[3] = 255;
        }
    }
}

namespace
{
void number(std::vector<std::uint8_t> &out, std::uint32_t value)
{
    for (int shift : {24, 16, 8, 0})
    {
        out.push_back(static_cast<std::uint8_t>(value >> shift));
    }
}
void chunk(std::vector<std::uint8_t> &out, const char *tag, const std::vector<std::uint8_t> &data)
{
    number(out, static_cast<std::uint32_t>(data.size()));
    const auto start = out.size();
    out.insert(out.end(), tag, tag + 4);
    out.insert(out.end(), data.begin(), data.end());
    number(out, static_cast<std::uint32_t>(crc32(0, out.data() + start, static_cast<uInt>(data.size() + 4))));
}
} // namespace

bool writePng(const std::filesystem::path &file, const Kaiwa::Platform::Image &image)
{
    RECORD_CALL();
    if (!valid(image))
    {
        return false;
    }
    const auto row = static_cast<std::size_t>(image.width) * 3 + 1;
    std::vector<std::uint8_t> raw(row * static_cast<std::size_t>(image.height));
    for (int y = 0; y < image.height; ++y)
    {
        for (int x = 0; x < image.width; ++x)
        {
            const auto src =
                static_cast<std::size_t>(y) * static_cast<std::size_t>(image.stride) + static_cast<std::size_t>(x) * 4;
            const auto dst = static_cast<std::size_t>(y) * row + 1 + static_cast<std::size_t>(x) * 3;
            raw[dst] = image.pixels[src + 2];
            raw[dst + 1] = image.pixels[src + 1];
            raw[dst + 2] = image.pixels[src];
        }
    }
    uLongf size = compressBound(Kaiwa::Compression::length<uLong>(raw.size()));
    std::vector<std::uint8_t> compressed(size);
    if (compress2(compressed.data(), &size, raw.data(), Kaiwa::Compression::length<uLong>(raw.size()), Z_BEST_SPEED) !=
        Z_OK)
    {
        return false;
    }
    compressed.resize(size);
    std::vector<std::uint8_t> png = {137, 80, 78, 71, 13, 10, 26, 10}, header;
    number(header, static_cast<std::uint32_t>(image.width));
    number(header, static_cast<std::uint32_t>(image.height));
    header.insert(header.end(), {8, 2, 0, 0, 0});
    chunk(png, "IHDR", header);
    chunk(png, "IDAT", compressed);
    chunk(png, "IEND", {});
    std::error_code ec;
    if (!file.parent_path().empty())
    {
        std::filesystem::create_directories(file.parent_path(), ec);
    }
    if (ec)
    {
        return false;
    }
    std::ofstream stream(file, std::ios::binary);
    stream.write(reinterpret_cast<const char *>(png.data()), static_cast<std::streamsize>(png.size()));
    stream.close();
    if (!stream.fail())
    {
        return true;
    }
    std::filesystem::remove(file, ec);
    return false;
}
} // namespace KaiwaUI::WatchScreenshot
