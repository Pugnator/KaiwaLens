/// @file text_cache.cc
/// @brief Spec 067, data-model CacheLine rules.

#include "screen_text/text_cache.hh"

#include <algorithm>
#include <cstdlib>
#include <utility>

namespace Kaiwa::ScreenText
{

std::optional<uint32_t> byteOffsetAt(const CacheLine &line, Point p)
{
    if (!contains(line.bounds, p) || line.text.empty())
    {
        return std::nullopt;
    }
    const double along =
        line.vertical ? (static_cast<double>(p.y - line.bounds.y) + 0.5) / static_cast<double>(line.bounds.height)
                      : (static_cast<double>(p.x - line.bounds.x) + 0.5) / static_cast<double>(line.bounds.width);

    if (!line.spans.empty())
    {
        for (const CharSpan &span : line.spans)
        {
            if (along >= span.start && along < span.end)
            {
                return span.byteOffset;
            }
        }
        return line.spans.back().byteOffset; // at the very end
    }

    // No spans: an even split by character.
    std::vector<uint32_t> starts;
    for (std::size_t i = 0; i < line.text.size(); ++i)
    {
        if ((static_cast<unsigned char>(line.text[i]) & 0xC0) != 0x80)
        {
            starts.push_back(static_cast<uint32_t>(i));
        }
    }
    const auto index =
        std::min(starts.size() - 1, static_cast<std::size_t>(along * static_cast<double>(starts.size())));
    return starts[index];
}

void TextCache::replace(const Rect &area, std::vector<CacheLine> lines)
{
    // A line read again unchanged keeps its id: a pointer resting on it, and
    // the lens's description of it, survive the read (spec 068 US3).
    std::vector<CacheLine> gone;
    for (auto it = m_lines.begin(); it != m_lines.end();)
    {
        if (contains(area, it->bounds))
        {
            gone.push_back(std::move(*it));
            it = m_lines.erase(it);
        }
        else
        {
            ++it;
        }
    }
    const auto near = [](const Rect &a, const Rect &b)
    {
        const int32_t slack = std::max(2, std::min(a.height, a.width) / 4);
        return std::abs(a.x - b.x) <= slack && std::abs(a.y - b.y) <= slack && std::abs(right(a) - right(b)) <= slack &&
               std::abs(bottom(a) - bottom(b)) <= slack;
    };
    // A line kept from another read that lies mostly under one read now is a
    // piece of it: the same column or row cut by an earlier read's edge
    // (JobQueue::regrow). The whole one replaces it, whichever read lands last.
    const auto overlap = [](const Rect &a, const Rect &b) -> int64_t
    {
        const int32_t w = std::min(right(a), right(b)) - std::max(a.x, b.x);
        const int32_t h = std::min(bottom(a), bottom(b)) - std::max(a.y, b.y);
        return w > 0 && h > 0 ? int64_t{w} * h : 0;
    };
    std::erase_if(m_lines,
                  [&](const CacheLine &old)
                  {
                      const int64_t area = int64_t{old.bounds.width} * old.bounds.height;
                      return area > 0 && std::any_of(lines.begin(), lines.end(), [&](const CacheLine &line)
                                                     { return overlap(old.bounds, line.bounds) * 10 >= area * 6; });
                  });
    for (CacheLine &line : lines)
    {
        line.id = 0;
        for (CacheLine &old : gone)
        {
            if (old.id != 0 && old.text == line.text && near(old.bounds, line.bounds))
            {
                line.id = old.id;
                old.id = 0; // each id goes to one line
                break;
            }
        }
        line.state = LineState::Current;
        if (line.id == 0)
        {
            line.id = m_nextId++;
        }
        m_lines.push_back(std::move(line));
    }
    ++m_generation;
}

void TextCache::add(std::vector<CacheLine> lines)
{
    for (CacheLine &line : lines)
    {
        line.id = m_nextId++;
        line.state = LineState::Current;
        m_lines.push_back(std::move(line));
    }
    ++m_generation;
}

int32_t TextCache::markStale(const Rect &changed)
{
    int32_t n = 0;
    for (CacheLine &line : m_lines)
    {
        if (line.state == LineState::Current && intersects(line.bounds, changed))
        {
            line.state = LineState::Stale;
            ++n;
        }
    }
    if (n > 0)
    {
        ++m_generation;
    }
    return n;
}

void TextCache::erase(const Rect &area)
{
    if (std::erase_if(m_lines, [&](const CacheLine &l) { return contains(area, l.bounds); }) > 0)
    {
        ++m_generation;
    }
}

const CacheLine *TextCache::lineAt(Point p) const
{
    for (const CacheLine &line : m_lines)
    {
        if (line.state == LineState::Current && contains(line.bounds, p))
        {
            return &line;
        }
    }
    return nullptr;
}

std::vector<const CacheLine *> TextCache::linesIn(const Rect &area) const
{
    std::vector<const CacheLine *> found;
    for (const CacheLine &line : m_lines)
    {
        if (line.state == LineState::Current && intersects(line.bounds, area))
        {
            found.push_back(&line);
        }
    }
    return found;
}

bool TextCache::staleAt(Point p) const
{
    return std::any_of(m_lines.begin(), m_lines.end(), [&](const CacheLine &line)
                       { return line.state == LineState::Stale && contains(line.bounds, p); });
}

bool TextCache::anyStaleIn(const Rect &area) const
{
    for (const CacheLine &line : m_lines)
    {
        if (line.state == LineState::Stale && intersects(line.bounds, area))
        {
            return true;
        }
    }
    return false;
}

int32_t TextCache::translate(const Rect &source, int32_t dx, int32_t dy)
{
    int32_t n = 0;
    for (CacheLine &line : m_lines)
    {
        if (!contains(source, line.bounds))
        {
            continue;
        }
        line.bounds.x += dx;
        line.bounds.y += dy;
        for (Point &p : line.polygon)
        {
            p.x += dx;
            p.y += dy;
        }
        ++n;
    }
    if (n > 0)
    {
        ++m_generation;
    }
    return n;
}

void TextCache::clear()
{
    m_lines.clear();
    ++m_generation;
}

} // namespace Kaiwa::ScreenText
