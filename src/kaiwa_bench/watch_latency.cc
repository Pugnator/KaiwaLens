/// @file watch_latency.cc
/// @brief Appearance-to-shown time of Watch's subtitles, from the real
/// stability rules over a timeline measured on a real video.
///
/// The timeline: every frame's band is read once with the engine (offline, as
/// slow as it needs to be), and a caption counts as really there from the
/// first frame of a text that then holds for three frames (150 ms). Watch is
/// then played over that timeline: at each of its ticks it sees the text of
/// the frame at that moment, a recognition time later, and feeds the very
/// Stability class the application uses.

#include "watch_latency.hh"
#include "serial_reads.hh"

#include "ocr/image_utils.hh"
#include "watch_cadence.hh"
#include "watch_stability.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <vector>

namespace Kaiwa::Bench
{

namespace
{

/// Kana, kanji and the long vowel mark, as UTF-8: the part of a read that
/// carries a caption, so punctuation noise is not a change.
std::string meaningful(const std::string &utf8)
{
    std::string out;
    for (std::size_t i = 0; i < utf8.size();)
    {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        std::size_t len = 1;
        uint32_t cp = c;
        if (c >= 0xF0)
        {
            len = 4;
            cp = c & 0x07;
        }
        else if (c >= 0xE0)
        {
            len = 3;
            cp = c & 0x0F;
        }
        else if (c >= 0xC0)
        {
            len = 2;
            cp = c & 0x1F;
        }
        for (std::size_t k = 1; k < len && i + k < utf8.size(); ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        if ((cp >= 0x3041 && cp <= 0x30FF) || (cp >= 0x4E00 && cp <= 0x9FFF))
        {
            out.append(utf8, i, len);
        }
        i += len;
    }
    return out;
}

/// The share of the longer text's characters that the two have in common.
double likeness(const std::string &a, const std::string &b)
{
    auto points = [](const std::string &s)
    {
        std::vector<std::string> out;
        for (std::size_t i = 0; i < s.size();)
        {
            const unsigned char c = static_cast<unsigned char>(s[i]);
            const std::size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
            out.push_back(s.substr(i, len));
            i += len;
        }
        return out;
    };
    auto pa = points(a);
    const auto pb = points(b);
    if (pa.empty() || pb.empty())
    {
        return pa.empty() && pb.empty() ? 1.0 : 0.0;
    }
    int32_t common = 0;
    for (const std::string &p : pb)
    {
        auto it = std::find(pa.begin(), pa.end(), p);
        if (it != pa.end())
        {
            pa.erase(it);
            ++common;
        }
    }
    return static_cast<double>(common) / static_cast<double>(std::max(points(a).size(), pb.size()));
}

/// The same caption, give or take a misread character.
bool alike(const std::string &a, const std::string &b)
{
    return likeness(a, b) >= 0.7;
}

struct Truth
{
    double at = 0.0;
    std::string text;
    bool appeared = false; ///< where nothing was shown before
};

struct Config
{
    const char *name;
    double interval;
    double hold;
    bool confirmSoon; ///< after a candidate, the next look comes at once
    double ocrSeconds;
};

double percentile(std::vector<double> v, double p)
{
    if (v.empty())
    {
        return 0.0;
    }
    std::sort(v.begin(), v.end());
    return v[std::min(v.size() - 1, static_cast<std::size_t>(p * static_cast<double>(v.size())))];
}

void simulate(const Config &config, const std::vector<std::string> &frames, int32_t fps,
              const std::vector<Truth> &truth)
{
    KaiwaUI::Watch::Stability stability;
    KaiwaUI::Watch::StabilityPolicy policy;
    policy.confirmations = 2;
    policy.holdSeconds = config.hold;
    policy.blankSeconds = 0.6;
    policy.showFirstAtOnce = true; // as Watch sets it with stabilize_text on

    struct Shown
    {
        double at;
        std::string text;
    };
    std::vector<Shown> shown;
    const double end = static_cast<double>(frames.size()) / fps;
    double tick = 0.0;
    int32_t looks = 0, reads = 0;
    SerialReads worker(config.ocrSeconds);
    while (tick < end || std::isfinite(worker.nextCompletion()))
    {
        if (worker.nextCompletion() <= tick || tick >= end)
        {
            const auto read = worker.complete();
            KaiwaUI::Watch::Observation seen;
            seen.text = frames[read.frame];
            if (stability.observe(std::move(seen), read.completed, policy))
            {
                shown.push_back({read.completed, stability.current().text});
            }
            ++reads;
            continue;
        }
        const std::size_t frame = std::min(frames.size() - 1, static_cast<std::size_t>(tick * fps));
        worker.submit(frame, tick);
        ++looks;
        tick += KaiwaUI::Watch::lookDelay(config.interval, config.confirmSoon && stability.pending());
    }

    std::vector<double> appear, replace;
    int32_t missed = 0;
    for (std::size_t i = 0; i < truth.size(); ++i)
    {
        const double until = (i + 1 < truth.size()) ? truth[i + 1].at : end;
        double found = -1.0;
        for (const Shown &s : shown)
        {
            if (s.at >= truth[i].at && s.at <= until && alike(s.text, truth[i].text))
            {
                found = s.at - truth[i].at;
                break;
            }
        }
        if (found < 0)
        {
            ++missed;
        }
        else
        {
            (truth[i].appeared ? appear : replace).push_back(found * 1000.0);
        }
    }
    // How many times the strip was rebuilt, against how many real changes
    // there were: the surplus is flicker, a misread shown before it corrects.
    std::printf("  %-34s %3zu change(s), %3zu shown, %2d missed | appear: median %4.0f p90 %4.0f ms (%zu) | replace: "
                "median %4.0f p90 %4.0f ms (%zu) | %d looks, %d completed reads\n",
                config.name, truth.size(), shown.size(), missed, percentile(appear, 0.5), percentile(appear, 0.9),
                appear.size(), percentile(replace, 0.5), percentile(replace, 0.9), replace.size(), looks, reads);
}

} // namespace

int measureWatchLatency(const WatchLatencyOptions &o, Kaiwa::OCR::PaddleOCREngine &engine)
{
    std::ostringstream cmd;
    cmd << "ffmpeg -v error -ss " << o.startAt << " -i \"" << o.video << "\" -t " << o.seconds << " -vf \"fps=" << o.fps
        << ",scale=" << o.width << ":" << o.height << "\" -pix_fmt bgra -f rawvideo -";
#ifdef _WIN32
    FILE *pipe = _popen(cmd.str().c_str(), "rb");
#else
    FILE *pipe = popen(cmd.str().c_str(), "r");
#endif
    if (pipe == nullptr)
    {
        std::printf("[watch] cannot start ffmpeg\n");
        return 1;
    }

    const int32_t top = static_cast<int32_t>(o.bandTop * o.height);
    const int32_t bandHeight = o.height - top;
    const int32_t left = static_cast<int32_t>(o.bandLeft * o.width);
    const int32_t right = static_cast<int32_t>(o.bandRight * o.width);
    const std::size_t frameBytes = static_cast<std::size_t>(o.width) * static_cast<std::size_t>(o.height) * 4;
    std::vector<std::uint8_t> raw(frameBytes);
    std::vector<std::string> frames;
    std::vector<std::uint8_t> previousBand;
    std::string previousText;
    std::vector<double> readMs;
    std::vector<float> sizes;   // the glyph size each frame's read reported (0: none)
    std::vector<float> heights; // and the height of its first box
    float previousSize = 0.0f;
    float previousHeight = 0.0f;

    while (std::fread(raw.data(), 1, frameBytes, pipe) == frameBytes)
    {
        Platform::Image band;
        band.width = right - left;
        band.height = bandHeight;
        band.stride = band.width * 4;
        band.scale = 1.0f;
        band.pixels.resize(static_cast<std::size_t>(band.stride) * static_cast<std::size_t>(bandHeight));
        for (int32_t y = 0; y < bandHeight; ++y)
        {
            std::copy_n(raw.begin() + (static_cast<std::ptrdiff_t>(top + y) * o.width + left) * 4, band.stride,
                        band.pixels.begin() + static_cast<std::ptrdiff_t>(y) * band.stride);
        }
        // A band that did not change reads the same: reuse it.
        if (!previousBand.empty() && previousBand == band.pixels)
        {
            frames.push_back(previousText);
            sizes.push_back(previousSize);
            heights.push_back(previousHeight);
            continue;
        }
        previousBand = band.pixels;
        const auto before = std::chrono::steady_clock::now();
        const auto result = engine.recognize(Kaiwa::OCR::captureToImage(band).view());
        readMs.push_back(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count());
        std::string joined;
        for (const auto &item : result.items)
        {
            if (item.confidence >= 0.3f)
            {
                joined += meaningful(item.text);
            }
        }
        previousText = joined;
        frames.push_back(joined);
        std::vector<float> glyphs;
        float boxHeight = 0.0f;
        for (const auto &item : result.items)
        {
            if (item.confidence >= 0.3f && item.glyph_size > 0.0f)
            {
                glyphs.push_back(item.glyph_size);
                if (boxHeight == 0.0f && item.polygon.size() >= 4)
                {
                    boxHeight = std::abs(item.polygon[3].y - item.polygon[0].y);
                }
            }
        }
        std::sort(glyphs.begin(), glyphs.end());
        previousSize = glyphs.empty() ? 0.0f : glyphs[glyphs.size() / 2];
        previousHeight = boxHeight;
        sizes.push_back(previousSize);
        heights.push_back(previousHeight);
    }
#ifdef _WIN32
    _pclose(pipe);
#else
    pclose(pipe);
#endif

    // The truth: a text that holds for three frames is really there.
    std::vector<Truth> truth;
    std::string stable;
    for (std::size_t i = 0; i + 2 < frames.size(); ++i)
    {
        const bool steady = alike(frames[i], frames[i + 1]) && alike(frames[i + 1], frames[i + 2]);
        if (steady && frames[i].size() >= 9 && !alike(frames[i], stable))
        {
            Truth t;
            t.at = static_cast<double>(i) / o.fps;
            t.text = frames[i];
            t.appeared = stable.empty();
            truth.push_back(t);
            stable = frames[i];
        }
        else if (frames[i].empty() && frames[i + 1].empty() && frames[i + 2].empty())
        {
            stable.clear(); // the caption went
        }
    }

    std::vector<double> sorted = readMs;
    std::sort(sorted.begin(), sorted.end());
    const double ocr = sorted.empty() ? 0.04 : sorted[sorted.size() / 2] / 1000.0;
    std::printf("[watch] %s\n", o.video.c_str());
    std::printf("[watch] %zu frames at %d a second, band from %.0f%% down, %zu read(s), median read %.0f ms\n",
                frames.size(), o.fps, o.bandTop * 100.0, readMs.size(), ocr * 1000.0);
    std::printf("[watch] captions that held for three frames: %zu\n", truth.size());
    {
        // The same caption read again and again: how much does its measured
        // size move from one read to the next? (The strip sizes its words from it.)
        std::vector<double> sizeMoves, heightMoves;
        for (std::size_t i = 1; i < frames.size(); ++i)
        {
            if (alike(frames[i], frames[i - 1]) && frames[i].size() >= 9 && sizes[i] > 0 && sizes[i - 1] > 0)
            {
                sizeMoves.push_back(std::abs(sizes[i] - sizes[i - 1]) / sizes[i - 1] * 100.0);
                if (heights[i] > 0 && heights[i - 1] > 0)
                {
                    heightMoves.push_back(std::abs(heights[i] - heights[i - 1]) / heights[i - 1] * 100.0);
                }
            }
        }
        std::size_t big = 0;
        for (double m : sizeMoves)
        {
            big += m > 10.0 ? 1 : 0;
        }
        std::printf("[watch] the same caption read twice running: glyph size moves median %.1f%%, p90 %.1f%%, over "
                    "10%% in %zu of %zu; box height moves median %.1f%%, p90 %.1f%%\n",
                    percentile(sizeMoves, 0.5), percentile(sizeMoves, 0.9), big, sizeMoves.size(),
                    percentile(heightMoves, 0.5), percentile(heightMoves, 0.9));
    }
    std::printf("[watch] estimated caption-to-shown delay: one worker, latest pending frame, median service time.\n"
                "[watch] Every look is submitted; pixel gating, capture/UI queues and language analysis are excluded.\n"
                "[watch] Reference captions are OCR-derived, not independently transcribed.\n");

    const Config configs[] = {
        {"owner's now: 400 ms, hold 300", 0.4, 0.3, false, ocr},
        {"  confirming look at once", 0.4, 0.3, true, ocr},
        {"  look every 200 ms", 0.2, 0.3, false, ocr},
        {"  look every 150 ms", 0.15, 0.3, false, ocr},
        {"  look every 150 ms + confirm at once", 0.15, 0.3, true, ocr},
        {"  400 ms, hold 200 + confirm at once", 0.4, 0.2, true, ocr},
        {"  400 ms, hold 120", 0.4, 0.12, false, ocr},
        {"  400 ms, hold 120 + confirm at once", 0.4, 0.12, true, ocr},
        {"  200 ms, hold 120", 0.2, 0.12, false, ocr},
        {"  200 ms, hold 120 + confirm at once", 0.2, 0.12, true, ocr},
        {"  200 ms, hold 200 + confirm at once", 0.2, 0.2, true, ocr},
        {"default: 100 ms, hold 120", 0.1, 0.12, false, ocr},
        {"  100 ms, hold 120 + confirm at once", 0.1, 0.12, true, ocr},
    };
    for (const Config &c : configs)
    {
        simulate(c, frames, o.fps, truth);
    }
    return 0;
}

} // namespace Kaiwa::Bench
