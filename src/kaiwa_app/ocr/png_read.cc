/// @file png_read.cc
/// @brief A PNG file as three-channel BGR (spec 019): the tests' and the
/// bench's fixtures, after cv::imread.

#include "png_read.hh"
#include "zlib_length.hh"

#include "path_utils.hh"

#include <zlib.h>

#include <cstdint>
#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <vector>

namespace Kaiwa::OCR
{
namespace
{

uint32_t bigEndian32(const uint8_t *p)
{
    return (static_cast<uint32_t>(p[0]) << 24) | (static_cast<uint32_t>(p[1]) << 16) |
           (static_cast<uint32_t>(p[2]) << 8) | static_cast<uint32_t>(p[3]);
}

Raster::Image refuse(std::string *why, const std::string &reason)
{
    if (why != nullptr)
    {
        *why = reason;
    }
    return {};
}

/// PNG's Paeth predictor (the specification's section 9.4).
uint8_t paeth(uint8_t a, uint8_t b, uint8_t c)
{
    const int32_t p = static_cast<int32_t>(a) + static_cast<int32_t>(b) - static_cast<int32_t>(c);
    const int32_t pa = std::abs(p - static_cast<int32_t>(a));
    const int32_t pb = std::abs(p - static_cast<int32_t>(b));
    const int32_t pc = std::abs(p - static_cast<int32_t>(c));
    if (pa <= pb && pa <= pc)
    {
        return a;
    }
    return pb <= pc ? b : c;
}

} // namespace

Raster::Image readPngAsBgr(const std::string &path, std::string *why)
{
    std::ifstream in(pathFromUtf8(path), std::ios::binary);
    if (!in)
    {
        return refuse(why, "cannot open " + path);
    }
    const std::vector<uint8_t> file((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
    if (file.size() < 8 + 25 || !std::equal(std::begin(kSignature), std::end(kSignature), file.begin()))
    {
        return refuse(why, path + " is not a PNG");
    }

    // The chunks: IHDR for the shape, every IDAT for the data, IEND to stop.
    // The rest (gAMA, sRGB, pHYs, text) are ignored, as cv::imread ignored
    // them: no gamma is applied.
    int32_t width = 0;
    int32_t height = 0;
    int32_t channels = 0;
    std::vector<uint8_t> compressed;
    for (std::size_t at = 8; at + 12 <= file.size();)
    {
        const uint32_t length = bigEndian32(&file[at]);
        const std::string type(reinterpret_cast<const char *>(&file[at + 4]), 4);
        if (at + 12 + length > file.size())
        {
            return refuse(why, path + ": a chunk runs past the end of the file");
        }
        const uint8_t *data = &file[at + 8];
        if (type == "IHDR")
        {
            width = static_cast<int32_t>(bigEndian32(data));
            height = static_cast<int32_t>(bigEndian32(data + 4));
            const uint8_t depth = data[8];
            const uint8_t colour = data[9];
            const uint8_t interlace = data[12];
            if (depth != 8 || interlace != 0)
            {
                return refuse(why, path + ": only 8-bit, non-interlaced PNGs are read here");
            }
            switch (colour)
            {
            case 0:
                channels = 1;
                break;
            case 2:
                channels = 3;
                break;
            case 4:
                channels = 2;
                break;
            case 6:
                channels = 4;
                break;
            default:
                return refuse(why, path + ": a palette PNG; only grey and RGB, with or without alpha, are read here");
            }
        }
        else if (type == "IDAT")
        {
            compressed.insert(compressed.end(), data, data + length);
        }
        else if (type == "IEND")
        {
            break;
        }
        at += 12 + length;
    }
    if (width <= 0 || height <= 0 || channels == 0 || compressed.empty())
    {
        return refuse(why, path + ": no image in it");
    }

    // One filter byte, then the row.
    const std::size_t rowBytes = static_cast<std::size_t>(width) * static_cast<std::size_t>(channels);
    std::vector<uint8_t> raw(static_cast<std::size_t>(height) * (rowBytes + 1));
    uLongf rawSize = Kaiwa::Compression::length<uLongf>(raw.size());
    if (uncompress(raw.data(), &rawSize, compressed.data(), Kaiwa::Compression::length<uLong>(compressed.size())) !=
            Z_OK ||
        rawSize != raw.size())
    {
        return refuse(why, path + ": the image data does not inflate to its size");
    }

    // Undo the filters in place, row by row; each row refers to the one
    // above it as already undone.
    std::vector<uint8_t> pixels(static_cast<std::size_t>(height) * rowBytes);
    const std::size_t bpp = static_cast<std::size_t>(channels);
    for (int32_t y = 0; y < height; ++y)
    {
        const uint8_t filter = raw[static_cast<std::size_t>(y) * (rowBytes + 1)];
        const uint8_t *src = &raw[static_cast<std::size_t>(y) * (rowBytes + 1) + 1];
        uint8_t *dst = &pixels[static_cast<std::size_t>(y) * rowBytes];
        const uint8_t *above = y > 0 ? dst - rowBytes : nullptr;
        for (std::size_t i = 0; i < rowBytes; ++i)
        {
            const uint8_t a = i >= bpp ? dst[i - bpp] : 0;
            const uint8_t b = above != nullptr ? above[i] : 0;
            const uint8_t c = above != nullptr && i >= bpp ? above[i - bpp] : 0;
            uint8_t predicted = 0;
            switch (filter)
            {
            case 0:
                break;
            case 1:
                predicted = a;
                break;
            case 2:
                predicted = b;
                break;
            case 3:
                predicted = static_cast<uint8_t>((static_cast<uint32_t>(a) + static_cast<uint32_t>(b)) / 2);
                break;
            case 4:
                predicted = paeth(a, b, c);
                break;
            default:
                return refuse(why, path + ": an unknown row filter");
            }
            dst[i] = static_cast<uint8_t>(src[i] + predicted);
        }
    }

    // RGB(A) or grey(+alpha) to BGR: the channels reordered or spread, the
    // alpha dropped rather than blended - what IMREAD_COLOR did.
    Raster::Image out(width, height, 3);
    for (int32_t y = 0; y < height; ++y)
    {
        const uint8_t *from = &pixels[static_cast<std::size_t>(y) * rowBytes];
        uint8_t *to = out.row(y);
        for (int32_t x = 0; x < width; ++x)
        {
            const uint8_t *p = from + static_cast<std::size_t>(x) * bpp;
            uint8_t *q = to + static_cast<std::size_t>(x) * 3;
            if (channels >= 3)
            {
                q[0] = p[2];
                q[1] = p[1];
                q[2] = p[0];
            }
            else
            {
                q[0] = q[1] = q[2] = p[0];
            }
        }
    }
    return out;
}

} // namespace Kaiwa::OCR
