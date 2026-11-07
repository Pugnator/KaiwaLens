#include "watch_frames.hh"
#include "metrics/profiler.hh"
#include <cstdlib>
#include <algorithm>
namespace KaiwaUI::Watch
{
namespace
{
bool exceedsThreshold(const Kaiwa::OCR::Raster::ImageView &frame, const Kaiwa::OCR::Raster::ImageView &previous,
                      double threshold)
{
    RECORD_CALL();

    // Spec 019: absdiff followed by mean, written out. One pass instead
    // of two and no temporary the size of the frame, which on a subtitle
    // strip re-read every 400 ms is the difference between allocating
    // nothing and allocating constantly.
    const int32_t channels = frame.channels;
    // Integer accumulation permits SIMD reduction; converting each byte
    // difference to double serialized the loop in the 1500x150 profile.
    std::uint64_t total = 0;
    std::size_t count = 0;
    for (int32_t y = 0; y < frame.height; ++y)
    {
        const uint8_t *a = frame.row(y);
        const uint8_t *b = previous.row(y);
        const int32_t n = frame.width * channels;
        for (int32_t i = 0; i < n; ++i)
        {
            total += static_cast<std::uint32_t>(std::abs(static_cast<int32_t>(a[i]) - static_cast<int32_t>(b[i])));
        }
        count += static_cast<std::size_t>(n);
    }
    const double score = count != 0 ? static_cast<double>(total) / static_cast<double>(count) : 0.0;
    return score > threshold;
}

} // namespace

bool frameChanged(const Kaiwa::OCR::Raster::Image &frame, const Kaiwa::OCR::Raster::Image &previous, double threshold,
                  const std::vector<Kaiwa::Platform::Rect> &textAreas)
{
    RECORD_CALL();
    if (previous.empty() || frame.width != previous.width || frame.height != previous.height ||
        frame.channels != previous.channels)
    {
        return true;
    }
    // A whole-region mean hides sparse new text outside the remembered
    // boxes. Compare 32px tiles (as the screen cache does), without crops.
    // A global mean above the threshold implies at least one tile above it.
    constexpr int32_t tile = 32;
    for (int32_t y = 0; y < frame.height; y += tile)
    {
        for (int32_t x = 0; x < frame.width; x += tile)
        {
            const int32_t width = std::min(tile, frame.width - x);
            const int32_t height = std::min(tile, frame.height - y);
            const int32_t stride = frame.width * frame.channels;
            const Kaiwa::OCR::Raster::ImageView current{frame.row(y) + x * frame.channels, width, height,
                                                        frame.channels, stride};
            const Kaiwa::OCR::Raster::ImageView old{previous.row(y) + x * frame.channels, width, height, frame.channels,
                                                    stride};
            if (exceedsThreshold(current, old, threshold))
            {
                return true;
            }
        }
    }
    // A small subtitle disappearing can be diluted below the whole-area mean.
    // Recheck the last detected text spans without allocating cropped images.
    for (const auto &area : textAreas)
    {
        const int left = std::clamp(area.x, 0, frame.width);
        const int top = std::clamp(area.y, 0, frame.height);
        const int right = std::clamp(area.x + area.width, 0, frame.width);
        const int bottom = std::clamp(area.y + area.height, 0, frame.height);
        if (right <= left || bottom <= top)
        {
            continue;
        }
        const int stride = frame.width * frame.channels;
        const Kaiwa::OCR::Raster::ImageView current{frame.row(top) + left * frame.channels, right - left, bottom - top,
                                                    frame.channels, stride};
        const Kaiwa::OCR::Raster::ImageView old{previous.row(top) + left * frame.channels, right - left, bottom - top,
                                                frame.channels, stride};
        if (exceedsThreshold(current, old, threshold))
        {
            return true;
        }
    }
    return false;
}
bool FrameMemory::needsRecognition(const Kaiwa::OCR::Raster::Image &frame, std::uint32_t session,
                                   const std::vector<Kaiwa::Platform::Rect> &textAreas, bool confirm, double threshold,
                                   Clock::time_point now)
{
    RECORD_CALL();
    if (session_ != session)
    {
        previous_ = {};
        textAreas_.clear();
        session_ = session;
    }
    if (!textAreas.empty())
    {
        textAreas_ = textAreas;
    }
    // Empty screens use the same discovery gate as known text. A bounded
    // probe also retries a failed read or a change below the pixel threshold.
    if (confirm || now - lastRead_ >= discoveryInterval || frameChanged(frame, previous_, threshold, textAreas_))
    {
        previous_ = frame;
        lastRead_ = now;
        return true;
    }
    return false;
}
} // namespace KaiwaUI::Watch
