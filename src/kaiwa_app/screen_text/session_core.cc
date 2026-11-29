/// @file session_core.cc
/// @brief Spec 067 T016, T018: the cache's decisions and its log.
///
/// The log carries geometry, reasons and times, never text or pixels
/// (FR-017, research R12).

#include "screen_text/session_core.hh"

#include "ocr/ocr_engine.hh"
#include "ocr/ocr_log.hh"
#include "popup_text.hh"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

namespace Kaiwa::ScreenText
{

namespace
{
const char *reasonName(JobReason r)
{
    switch (r)
    {
    case JobReason::Damage:
        return "damage";
    case JobReason::Overlay:
        return "overlay";
    case JobReason::Lookup:
        return "lookup";
    case JobReason::MonitorEntered:
        return "monitor";
    case JobReason::Resumed:
        return "resumed";
    }
    return "?";
}

/// A whole monitor is read in bands this tall [H].
constexpr int32_t kBandHeight = 270;
} // namespace

void SessionCore::readEverything(Clock::time_point now, JobReason why)
{
    m_cache.clear();
    m_jobs.clear();
    m_moving.clear();
    // In bands, so the one nearest the pointer is read first (FR-005).
    for (int32_t y = m_monitor.y; y < bottom(m_monitor); y += kBandHeight)
    {
        const Rect band = clip(Rect{m_monitor.x, y, m_monitor.width, kBandHeight + kLineHeight}, m_monitor);
        if (!band.empty())
        {
            m_jobs.add(band, why, now);
        }
    }
}

void SessionCore::onFrame(Platform::ScreenStream::Frame frame, Clock::time_point now)
{
    if (frame.image.empty())
    {
        return;
    }
    ++m_counters.frames;

    // A new monitor, another size or scale: nothing known applies. The first
    // frame is this case too: the whole monitor is read, in bands.
    const Rect before = m_grid.monitor();
    const bool hadFrame = !m_frame.empty();
    std::vector<int32_t> changed = m_grid.update(frame.image, frame.damage, now);
    m_monitor = m_grid.monitor();
    if (!hadFrame || m_monitor != before)
    {
        readEverything(now, JobReason::MonitorEntered);
        m_frame = std::move(frame.image);
        m_sequence = frame.sequence;
        m_counters.tilesChanged += static_cast<int64_t>(changed.size());
        return;
    }

    // Blocks that moved keep their lines: translated, not read again. The
    // tiles they landed on changed, but what is there is known.
    std::vector<Rect> landed;
    for (const auto &move : frame.moves)
    {
        if (m_cache.translate(move.source, move.dx, move.dy) > 0)
        {
            landed.push_back(
                Rect{move.source.x + move.dx, move.source.y + move.dy, move.source.width, move.source.height});
        }
    }

    // Moving pictures first, so the tiles of a video that just began playing
    // are already known as such when they are looked at below.
    applyMoving(now);

    std::vector<Rect> rects;
    for (int32_t index : changed)
    {
        const Rect tile = m_grid.tileRect(index);
        const bool known = std::any_of(landed.begin(), landed.end(), [&](const Rect &r) { return contains(r, tile); });
        if (known)
        {
            continue;
        }
        // A caption over a video is overwritten by a new one: it stops being
        // true at once. The picture itself is never read, so a moving tile
        // makes no job.
        const bool inPicture = m_moving.moving(index);
        // A caption over a video keeps its own pixels while the picture
        // around it changes: its line stays true until the caption does.
        if (!(inPicture && m_grid.stillRun(index) >= kOverlayFrames))
        {
            m_cache.markStale(tile);
        }
        // Around and among the moving tiles, a playing picture's box holds
        // what changes less often: the player's controls and progress bar,
        // quiet parts of the picture, tiles half on its edge. With captions
        // left to Watch nothing there is text to read while it plays, and
        // reading it cost a fifth of a core beside a video (decision log 024).
        const bool besidePicture = !m_readCaptions && std::any_of(m_moving.areas().begin(), m_moving.areas().end(),
                                                                  [&](const MovingAreas::Area &a)
                                                                  { return intersects(grow(a.bounds, kTile), tile); });
        if (inPicture || besidePicture)
        {
            continue;
        }
        rects.push_back(tile);
        m_jobs.noteChange(tile, now, m_still);
    }
    m_counters.tilesChanged += static_cast<int64_t>(rects.size());
    m_jobs.addDamage(rects, m_cache, m_monitor, now, m_still);

    m_frame = std::move(frame.image);
    m_sequence = frame.sequence;
}

void SessionCore::applyMoving(Clock::time_point now)
{
    const auto change = m_moving.update(m_grid, now);
    for (const Rect &area : change.started)
    {
        // A picture is not text: what was read there is forgotten and no
        // reading of it is left waiting.
        m_cache.erase(area);
        m_jobs.withdrawWithin(area);
        LOG_INFO("[screen text] moving picture at ({},{} {}x{}): left alone{}\n", area.x, area.y, area.width,
                 area.height, m_readCaptions ? ", its still captions are read" : " (its subtitles are Watch's)");
    }
    for (const Rect &area : change.stopped)
    {
        // It stopped (paused): ordinary screen again, read whole once.
        m_jobs.add(clip(grow(area, kLineHeight), m_monitor), JobReason::Damage, now + m_still);
        LOG_INFO("[screen text] picture at ({},{} {}x{}) stopped: read again\n", area.x, area.y, area.width,
                 area.height);
    }
    for (const Rect &overlay : m_readCaptions ? change.overlays : std::vector<Rect>{})
    {
        // A caption that holds still over the picture, read as it is.
        const Rect wanted = clip(grow(overlay, kLineHeight), m_monitor);
        if (!wanted.empty())
        {
            m_jobs.add(wanted, JobReason::Overlay, now);
        }
    }
}

void SessionCore::tick(Clock::time_point now)
{
    if (!m_frame.empty())
    {
        applyMoving(now);
    }
}

std::optional<Read> SessionCore::nextRead(Point pointer, Clock::time_point now)
{
    while (true)
    {
        auto job = m_jobs.take(pointer, now, m_sequence);
        if (!job.has_value())
        {
            return std::nullopt;
        }
        const Rect area = clip(job->rect, m_monitor);
        if (area.empty() || m_frame.empty())
        {
            m_jobs.finish(job->id);
            continue;
        }

        // The crop, in the frame's pixels.
        const float scale = m_frame.scale;
        const int32_t x0 = static_cast<int32_t>(std::floor((area.x - m_frame.originX) * scale));
        const int32_t y0 = static_cast<int32_t>(std::floor((area.y - m_frame.originY) * scale));
        const int32_t x1 =
            std::min(m_frame.width, static_cast<int32_t>(std::ceil((right(area) - m_frame.originX) * scale)));
        const int32_t y1 =
            std::min(m_frame.height, static_cast<int32_t>(std::ceil((bottom(area) - m_frame.originY) * scale)));
        if (x1 <= x0 || y1 <= y0)
        {
            m_jobs.finish(job->id);
            continue;
        }

        Read read;
        read.jobId = job->id;
        read.reason = job->reason;
        read.waitedSince = job->dueAt;
        Platform::Image &crop = read.crop;
        crop.width = x1 - x0;
        crop.height = y1 - y0;
        crop.stride = crop.width * 4;
        crop.scale = scale;
        crop.originX = m_frame.originX + static_cast<int32_t>(std::lround(x0 / scale));
        crop.originY = m_frame.originY + static_cast<int32_t>(std::lround(y0 / scale));
        crop.pixels.resize(static_cast<std::size_t>(crop.stride) * static_cast<std::size_t>(crop.height));
        for (int32_t y = 0; y < crop.height; ++y)
        {
            std::memcpy(crop.pixels.data() + static_cast<std::size_t>(y) * static_cast<std::size_t>(crop.stride),
                        m_frame.pixels.data() +
                            static_cast<std::size_t>(y0 + y) * static_cast<std::size_t>(m_frame.stride) +
                            static_cast<std::size_t>(x0) * 4,
                        static_cast<std::size_t>(crop.stride));
        }

        LOG_INFO("[screen text] read #{} {} ({},{} {}x{}) after {} ms\n", job->id, reasonName(job->reason), area.x,
                 area.y, area.width, area.height,
                 std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::milliseconds>(now - job->dueAt).count()));
        return read;
    }
}

bool SessionCore::onResult(uint64_t jobId, std::vector<CacheLine> lines, const ReadStats &stats, Clock::time_point now)
{
    (void)now;
    const Job *job = m_jobs.find(jobId);
    const Rect area = job != nullptr ? job->rect : Rect{};
    const bool overlay = job != nullptr && job->reason == JobReason::Overlay;
    const bool kept = m_jobs.finish(jobId);
    if (!kept || job == nullptr)
    {
        ++m_counters.jobsDropped;
        LOG_INFO("[screen text] read #{} dropped: the screen changed under it ({:.0f} ms)\n", jobId, stats.readMs);
        return false;
    }

    ++m_counters.jobsRead;
    m_counters.readMs += stats.readMs;
    for (CacheLine &line : lines)
    {
        line.source = overlay ? LineSource::Overlay : LineSource::Screen;
    }
    if (!overlay)
    {
        // What a read finds inside a picture that began moving meanwhile is
        // the picture, not text.
        std::erase_if(lines,
                      [&](const CacheLine &l)
                      {
                          for (const auto &moving : m_moving.areas())
                          {
                              if (contains(moving.bounds, l.bounds))
                              {
                                  return true;
                              }
                          }
                          return false;
                      });
    }
    if (m_band)
    {
        // A read begun before Watch's band was drawn, or wider than it: what it
        // found in the band is Watch's to answer for (FR-021).
        std::erase_if(lines, [&](const CacheLine &l) { return intersects(*m_band, l.bounds); });
    }
    const std::size_t count = lines.size();
    // A box touching a side of the job that is not the monitor's: the line
    // goes on, once (R4). The new job reads again over a larger area.
    for (const CacheLine &line : lines)
    {
        m_jobs.regrow(jobId, line.bounds, m_monitor);
    }
    m_cache.replace(area, std::move(lines));
    LOG_INFO("[screen text] read #{} kept: {} line(s), {:.0f} ms, det {} rec {}\n", jobId, count, stats.readMs,
             stats.detOnGpu ? "gpu" : "cpu", stats.recOnGpu ? "gpu" : "cpu");
    return true;
}

std::vector<CacheLine> SessionCore::linesFrom(const std::vector<Kaiwa::OCR::OCRTextResult> &items, double originX,
                                              double originY, double scale, Clock::time_point now,
                                              bool hidePrintedFurigana)
{
    std::vector<PopupText::TextBox> boxes;
    std::vector<std::string> texts;
    std::vector<float> confidences;
    for (const auto &item : items)
    {
        std::vector<std::pair<float, float>> corners;
        for (const auto &p : item.polygon)
        {
            corners.emplace_back(p.x, p.y);
        }
        boxes.push_back(PopupText::boxAround(corners));
        boxes.back().vertical = item.vertical;
        texts.push_back(item.text);
        confidences.push_back(item.confidence);
    }
    const std::vector<PopupText::LineVerdict> verdicts =
        PopupText::judgeLines(boxes, texts, confidences, hidePrintedFurigana);

    std::vector<CacheLine> lines;
    for (std::size_t n = 0; n < items.size(); ++n)
    {
        const auto &item = items[n];
        if (verdicts[n] != PopupText::LineVerdict::Shown || item.polygon.size() < 4 || item.text.empty())
        {
            continue;
        }
        CacheLine line;
        line.text = item.text;
        line.displayText = item.display_text;
        line.vertical = item.vertical;
        line.glyphSize = item.glyph_size / static_cast<float>(scale);
        line.confidence = item.confidence;
        line.spans = item.spans;
        line.constructions = item.constructions;
        line.readAt = now;
        int32_t minX = std::numeric_limits<int32_t>::max();
        int32_t minY = minX;
        int32_t maxX = std::numeric_limits<int32_t>::min();
        int32_t maxY = maxX;
        for (std::size_t i = 0; i < 4; ++i)
        {
            const Point p{static_cast<int32_t>(std::lround(originX + item.polygon[i].x / scale)),
                          static_cast<int32_t>(std::lround(originY + item.polygon[i].y / scale))};
            line.polygon[i] = p;
            minX = std::min(minX, p.x);
            minY = std::min(minY, p.y);
            maxX = std::max(maxX, p.x);
            maxY = std::max(maxY, p.y);
        }
        line.bounds = Rect{minX, minY, maxX - minX, maxY - minY};
        lines.push_back(std::move(line));
    }
    return lines;
}

void SessionCore::applyMask()
{
    std::vector<Rect> areas = m_own;
    if (m_band)
    {
        areas.push_back(*m_band);
    }
    m_grid.setMasked(areas);
}

void SessionCore::setWatchBand(std::optional<Rect> band, std::vector<CacheLine> lines)
{
    // Their own ids, apart from the cache's: the lens describes the cache's
    // lines by id, and Watch's are not among them.
    constexpr uint64_t kBandIds = uint64_t{1} << 62;
    uint64_t id = kBandIds;
    for (CacheLine &line : lines)
    {
        line.id = id++;
        line.state = LineState::Current;
        line.source = LineSource::Watch;
    }
    const bool bandMoved = band != m_band;
    m_band = band;
    m_bandLines = band ? std::move(lines) : std::vector<CacheLine>{};
    if (bandMoved)
    {
        if (m_band)
        {
            m_cache.erase(*m_band); // Watch's to answer for now
        }
        applyMask();
    }
}

bool SessionCore::inWatchBand(Point p) const
{
    return m_band && contains(*m_band, p);
}

const CacheLine *SessionCore::answerLineAt(Point p) const
{
    if (inWatchBand(p))
    {
        for (const CacheLine &line : m_bandLines)
        {
            if (contains(line.bounds, p))
            {
                return &line;
            }
        }
        return nullptr;
    }
    return m_cache.lineAt(p);
}

bool SessionCore::canAnswer(const Rect &area) const
{
    if (m_frame.empty() || area.empty() || clip(area, m_monitor) != area)
    {
        return false;
    }
    if (m_band && intersects(*m_band, area))
    {
        return false; // Watch reads there: a capture of it reads the screen as without the mode
    }
    for (const Job &job : m_jobs.jobs())
    {
        if ((job.state == JobState::Waiting || job.state == JobState::Reading) && intersects(job.rect, area))
        {
            return false; // still to be read, or being read
        }
    }
    return !m_cache.anyStaleIn(area) && !m_cache.linesIn(area).empty();
}

void SessionCore::lookupAt(Point p, Clock::time_point now)
{
    if (inWatchBand(p))
    {
        return; // Watch reads its band; nothing of the cache's to read there
    }
    // About four lines around the pointer, as wide as a long line.
    const Rect around = clip(Rect{p.x - 400, p.y - 2 * kLineHeight, 800, 4 * kLineHeight}, m_monitor);
    if (!around.empty())
    {
        m_jobs.add(around, JobReason::Lookup, now);
    }
}

void SessionCore::resume(Clock::time_point now)
{
    readEverything(now, JobReason::Resumed);
}

SessionCore::Counters SessionCore::takeCounters()
{
    Counters out = m_counters;
    m_counters = Counters{};
    return out;
}

} // namespace Kaiwa::ScreenText
