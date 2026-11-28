/// @file screen_text_replay.cc
/// @brief Spec 067 T038: a video played into the cache, measured.
///
/// The frames come from ffmpeg at the cache's own cadence, so nothing here
/// depends on a window or a display. The clock is virtual, one frame interval
/// per frame; a read advances it by the time the engine really took, so a
/// result lands a few frames after it was asked for, and a change meanwhile
/// drops it, as in the application.

#include "screen_text_replay.hh"

#include "ocr/image_utils.hh"
#include "ocr/ocr_engine.hh"
#include "screen_text/session_core.hh"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace Kaiwa::Bench
{

namespace
{
using namespace Kaiwa::ScreenText;
using Clock = SessionCore::Clock;

struct Cue
{
    double start = 0;
    double end = 0;
    std::u32string text;
};

std::u32string toU32(const std::string &utf8)
{
    std::u32string out;
    for (std::size_t i = 0; i < utf8.size();)
    {
        const unsigned char c = static_cast<unsigned char>(utf8[i]);
        uint32_t cp = 0;
        int32_t len = 1;
        if (c < 0x80)
        {
            cp = c;
        }
        else if ((c >> 5) == 0x6)
        {
            cp = c & 0x1F;
            len = 2;
        }
        else if ((c >> 4) == 0xE)
        {
            cp = c & 0x0F;
            len = 3;
        }
        else
        {
            cp = c & 0x07;
            len = 4;
        }
        for (int32_t k = 1; k < len && i + static_cast<std::size_t>(k) < utf8.size(); ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + static_cast<std::size_t>(k)]) & 0x3F);
        }
        i += static_cast<std::size_t>(len);
        // Only what carries meaning: kana, kanji, and the long vowel mark.
        if ((cp >= 0x3041 && cp <= 0x30FF) || (cp >= 0x4E00 && cp <= 0x9FFF) || cp == 0x30FC)
        {
            out.push_back(static_cast<char32_t>(cp));
        }
    }
    return out;
}

double parseTime(const std::string &t)
{
    int32_t h = 0, m = 0, s = 0, ms = 0;
    if (std::sscanf(t.c_str(), "%d:%d:%d,%d", &h, &m, &s, &ms) == 4)
    {
        return h * 3600.0 + m * 60.0 + s + ms / 1000.0;
    }
    return 0.0;
}

std::vector<Cue> readCues(const std::string &path)
{
    std::vector<Cue> cues;
    std::ifstream in(path);
    std::string line;
    Cue cue;
    bool inText = false;
    std::string text;
    auto flush = [&]
    {
        if (inText && !text.empty())
        {
            cue.text = toU32(text);
            if (!cue.text.empty())
            {
                cues.push_back(cue);
            }
        }
        inText = false;
        text.clear();
    };
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
        {
            line.pop_back();
        }
        const auto arrow = line.find(" --> ");
        if (arrow != std::string::npos)
        {
            flush();
            cue = Cue{};
            cue.start = parseTime(line.substr(0, arrow));
            cue.end = parseTime(line.substr(arrow + 5));
            inText = true;
        }
        else if (line.empty())
        {
            flush();
        }
        else if (inText)
        {
            text += line;
        }
    }
    flush();
    return cues;
}

/// The share of @p cue's characters found among @p seen (a multiset overlap).
double overlap(const std::u32string &cue, const std::u32string &seen)
{
    if (cue.empty())
    {
        return 0.0;
    }
    std::map<char32_t, int32_t> have;
    for (char32_t c : seen)
    {
        ++have[c];
    }
    int32_t hit = 0;
    for (char32_t c : cue)
    {
        auto it = have.find(c);
        if (it != have.end() && it->second > 0)
        {
            --it->second;
            ++hit;
        }
    }
    return static_cast<double>(hit) / static_cast<double>(cue.size());
}

double median(std::vector<double> v)
{
    if (v.empty())
    {
        return 0.0;
    }
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

std::string shell(const std::string &cmd)
{
    return cmd;
}
} // namespace

int replayScreenText(const ReplayOptions &o, Kaiwa::OCR::PaddleOCREngine &engine)
{
    const int32_t fps = 1000 / std::max(1, o.frameMs);
    std::ostringstream cmd;
    cmd << "ffmpeg -v error -ss " << o.startAt << " -i \"" << o.video << "\" -t " << o.seconds << " -vf \"fps=" << fps
        << ",";
    if (o.windowed)
    {
        const int32_t w = o.width * 3 / 4;
        const int32_t h = o.height * 3 / 4;
        cmd << "scale=" << w << ":" << h << ",pad=" << o.width << ":" << o.height << ":" << (o.width - w) / 2 << ":"
            << (o.height - h) / 2;
    }
    else
    {
        cmd << "scale=" << o.width << ":" << o.height;
    }
    cmd << "\" -pix_fmt bgra -f rawvideo -";
#ifdef _WIN32
    FILE *pipe = _popen(shell(cmd.str()).c_str(), "rb");
#else
    FILE *pipe = popen(shell(cmd.str()).c_str(), "r");
#endif
    if (pipe == nullptr)
    {
        std::printf("[replay] cannot start ffmpeg\n");
        return 1;
    }

    const std::vector<Cue> cues = o.srt.empty() ? std::vector<Cue>{} : readCues(o.srt);
    SessionCore core(std::chrono::milliseconds(o.frameMs));
    core.readCaptionsOverVideo(o.readCaptions); // off as in the app (013); --read-captions for 004's way
    const auto epoch = Clock::now();
    const std::size_t frameBytes = static_cast<std::size_t>(o.width) * static_cast<std::size_t>(o.height) * 4;
    std::vector<std::uint8_t> raw(frameBytes);

    struct Flying
    {
        uint64_t id = 0;
        double doneAt = 0; ///< virtual seconds when its result is delivered
        std::vector<CacheLine> lines;
        ReadStats stats;
    };
    std::optional<Flying> flying;

    int64_t frames = 0;
    double readMs = 0.0;
    // Lens Mode (spec 068 T026, SC-004): the lens draws a mark over each current
    // line. Per frame: whether a current line lies over a tile that changed in it
    // (a mark over text that moved), and for each line made stale, how long until
    // a current line covers its place again (new text marked).
    int64_t framesMarkOverChange = 0;
    struct StalePlace
    {
        Rect place;
        double first = 0; ///< when the line went stale
        double last = 0;  ///< when its place last changed: a scroll's end
    };
    std::map<uint64_t, StalePlace> staleSince; ///< by line id
    std::vector<double> markDelays;            ///< from the place's last change (the page settled)
    std::vector<double> markDelaysFirst;       ///< from the first change (the scroll began)
    int64_t goneUnmarked = 0;                  ///< stale places where no text came back (the region went blank)
    double compareMs = 0.0;                    ///< the cache's own work on each frame: the tiles, the moving areas
    int32_t readsDamage = 0, readsOverlay = 0, readsOther = 0, dropped = 0;
    double msDamage = 0, msOverlay = 0, msOther = 0;
    int64_t overlayPixels = 0;
    std::vector<double> perRead;
    double firstMoving = -1.0;
    std::vector<double> delay(cues.size(), -1.0);
    // What a read of the whole frame at the middle of each cue finds: the most a
    // cache could find, since the cue text is not always what the video shows.
    std::vector<bool> ceiling(cues.size(), false);
    std::vector<bool> ceilingDone(cues.size(), false);

    while (std::fread(raw.data(), 1, frameBytes, pipe) == frameBytes)
    {
        const double t = static_cast<double>(frames) * o.frameMs / 1000.0;
        const auto now = epoch + std::chrono::microseconds(static_cast<int64_t>(t * 1e6));

        Platform::ScreenStream::Frame f;
        f.image.width = o.width;
        f.image.height = o.height;
        f.image.stride = o.width * 4;
        f.image.scale = 1.0f;
        f.image.pixels = raw;
        f.sequence = static_cast<uint64_t>(frames + 1);
        const auto compareStart = Clock::now();
        core.onFrame(std::move(f), now);
        compareMs += std::chrono::duration<double, std::milli>(Clock::now() - compareStart).count();
        ++frames;

        {
            const TileGrid &grid = core.grid();
            bool overChange = false;
            for (int32_t tile = 0; tile < grid.tileCount() && !overChange; ++tile)
            {
                const auto at = grid.changedAt(tile);
                if (!at || *at != now)
                {
                    continue;
                }
                const Rect r = grid.tileRect(tile);
                for (const CacheLine &line : core.cache().all())
                {
                    if (line.state == LineState::Current && intersects(line.bounds, r))
                    {
                        overChange = true;
                        break;
                    }
                }
            }
            framesMarkOverChange += overChange ? 1 : 0;
            std::set<uint64_t> present;
            for (const CacheLine &line : core.cache().all())
            {
                present.insert(line.id);
                if (line.state == LineState::Stale && !staleSince.count(line.id))
                {
                    staleSince[line.id] = {line.bounds, t, t};
                }
            }
            for (auto it = staleSince.begin(); it != staleSince.end();)
            {
                for (int32_t tile : grid.tilesIn(it->second.place))
                {
                    const auto at = grid.changedAt(tile);
                    if (at && *at == now)
                    {
                        it->second.last = t; // still changing there
                        break;
                    }
                }
                bool marked = false;
                for (const CacheLine &line : core.cache().all())
                {
                    if (line.state == LineState::Current && intersects(line.bounds, it->second.place))
                    {
                        marked = true;
                        break;
                    }
                }
                if (marked)
                {
                    markDelays.push_back(t - it->second.last);
                    markDelaysFirst.push_back(t - it->second.first);
                    it = staleSince.erase(it);
                }
                else if (!present.count(it->first) && t - it->second.last > 5.0)
                {
                    ++goneUnmarked; // replaced by nothing for 5 s: no text there now
                    it = staleSince.erase(it);
                }
                else
                {
                    ++it;
                }
            }
        }

        if (firstMoving < 0 && !core.movingAreas().areas().empty())
        {
            firstMoving = t;
        }

        // A read that has taken its time lands now.
        if (flying && t >= flying->doneAt)
        {
            const bool kept = core.onResult(flying->id, std::move(flying->lines), flying->stats, now);
            dropped += kept ? 0 : 1;
            flying.reset();
        }
        if (!flying)
        {
            if (auto read = core.nextRead(Point{o.width / 2, o.height - 80}, now))
            {
                const auto before = Clock::now();
                const auto image = Kaiwa::OCR::captureToImage(read->crop);
                const auto result = engine.recognize(image.view());
                const double ms = std::chrono::duration<double, std::milli>(Clock::now() - before).count();
                readMs += ms;
                perRead.push_back(ms);
                (read->reason == JobReason::Overlay  ? readsOverlay
                 : read->reason == JobReason::Damage ? readsDamage
                                                     : readsOther)++;
                (read->reason == JobReason::Overlay  ? msOverlay
                 : read->reason == JobReason::Damage ? msDamage
                                                     : msOther) += ms;
                if (read->reason == JobReason::Overlay)
                {
                    if (std::getenv("KAIWA_REPLAY_TRACE") != nullptr)
                    {
                        std::printf("[trace] %.1f s overlay (%d,%d %dx%d) %.0f ms, %zu line(s)\n", t,
                                    read->crop.originX, read->crop.originY, read->crop.width, read->crop.height, ms,
                                    result.items.size());
                    }
                    overlayPixels += static_cast<int64_t>(read->crop.width) * read->crop.height;
                }
                Flying fl;
                fl.id = read->jobId;
                fl.doneAt = t + ms / 1000.0;
                fl.lines =
                    SessionCore::linesFrom(result.items, read->crop.originX, read->crop.originY, read->crop.scale, now);
                fl.stats.readMs = ms;
                flying = std::move(fl);
            }
        }

        // The ceiling: the whole frame read once at the middle of each cue.
        for (std::size_t i = 0; i < cues.size(); ++i)
        {
            const double mid = 0.5 * (cues[i].start + cues[i].end);
            const double video = o.startAt + t;
            if (!ceilingDone[i] && video >= mid && video < mid + 0.2 && mid >= o.startAt)
            {
                ceilingDone[i] = true;
                const auto whole = engine.recognize(
                    Kaiwa::OCR::captureToImage(Platform::Image{o.width, o.height, o.width * 4, raw, 0, 0, 1.0f})
                        .view());
                std::u32string seenNow;
                for (const auto &item : whole.items)
                {
                    seenNow += toU32(item.text);
                }
                ceiling[i] = overlap(cues[i].text, seenNow) >= 0.6;
            }
        }

        // Which cues does the cache hold right now?
        if (!cues.empty())
        {
            std::u32string known;
            for (const CacheLine &line : core.cache().all())
            {
                if (line.state == LineState::Current)
                {
                    known += toU32(line.text);
                }
            }
            const double video = o.startAt + t;
            for (std::size_t i = 0; i < cues.size(); ++i)
            {
                if (delay[i] < 0 && video >= cues[i].start && video <= cues[i].end &&
                    overlap(cues[i].text, known) >= 0.6)
                {
                    delay[i] = video - cues[i].start;
                }
            }
        }
    }
#ifdef _WIN32
    _pclose(pipe);
#else
    pclose(pipe);
#endif

    const double seconds = static_cast<double>(frames) * o.frameMs / 1000.0;
    int32_t inWindow = 0, found = 0, ceilingFound = 0;
    std::vector<double> delays;
    for (std::size_t i = 0; i < cues.size(); ++i)
    {
        const double a = cues[i].start;
        if (a >= o.startAt && cues[i].end <= o.startAt + seconds)
        {
            ++inWindow;
            ceilingFound += ceiling[i] ? 1 : 0;
            if (delay[i] >= 0)
            {
                ++found;
                delays.push_back(delay[i]);
            }
        }
    }

    std::printf("[replay] %s\n", o.video.c_str());
    std::printf("[replay] %lld frame(s) = %.1f s of video at %dx%d%s, one frame per %d ms\n",
                static_cast<long long>(frames), seconds, o.width, o.height, o.windowed ? " (windowed)" : "", o.frameMs);
    std::printf("[replay] moving picture first seen at %.1f s\n", firstMoving);
    std::printf("[replay] reads: %d damage, %d overlay, %d other; %d dropped\n", readsDamage, readsOverlay, readsOther,
                dropped);
    std::printf(
        "[replay] reading time by reason: damage %.0f ms, overlay %.0f ms (mean overlay %.0f px), other %.0f ms\n",
        msDamage, msOverlay, readsOverlay > 0 ? static_cast<double>(overlayPixels) / readsOverlay : 0.0, msOther);
    std::printf("[replay] reading time %.0f ms in %.1f s = %.1f%% of one core (median read %.0f ms)\n", readMs, seconds,
                seconds > 0 ? 100.0 * readMs / (seconds * 1000.0) : 0.0, median(perRead));
    {
        std::vector<double> sorted = markDelays;
        std::sort(sorted.begin(), sorted.end());
        const auto within = std::count_if(sorted.begin(), sorted.end(), [](double d) { return d <= 1.0; });
        std::printf(
            "[replay] lens: a mark over changed text in %lld of %lld frame(s); text marked again after the "
            "page settled there: "
            "%zu time(s), median %.2f s, p95 %.2f s, %.0f%% within 1 s (from the change's start: median %.2f s); "
            "%lld place(s) left with no text\n",
            static_cast<long long>(framesMarkOverChange), static_cast<long long>(frames), sorted.size(), median(sorted),
            sorted.empty() ? 0.0 : sorted[static_cast<std::size_t>(0.95 * (sorted.size() - 1))],
            sorted.empty() ? 0.0 : 100.0 * static_cast<double>(within) / static_cast<double>(sorted.size()),
            median(markDelaysFirst), static_cast<long long>(goneUnmarked));
    }
    std::printf("[replay] comparing frames %.0f ms = %.1f%% of one core; with the reading, %.1f%% (captions %s; the "
                "stream's own copy of each frame is not counted)\n",
                compareMs, seconds > 0 ? 100.0 * compareMs / (seconds * 1000.0) : 0.0,
                seconds > 0 ? 100.0 * (compareMs + readMs) / (seconds * 1000.0) : 0.0,
                o.readCaptions ? "read" : "not read");
    if (!cues.empty())
    {
        std::printf("[replay] a whole-frame read at mid-cue finds %d of %d cues\n", ceilingFound, inWindow);
        std::printf(
            "[replay] cues inside the window: %d; found: %d (%.0f%%); delay after the cue began: median %.2f s\n",
            inWindow, found, inWindow > 0 ? 100.0 * found / inWindow : 0.0, median(delays));
    }
    return 0;
}

} // namespace Kaiwa::Bench
