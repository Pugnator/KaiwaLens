/// @file text_cache.cc
/// @brief Spec 067, data-model CacheLine rules.

#include "screen_text/text_cache.hh"

#include <utility>

namespace Kaiwa::ScreenText
{

void TextCache::replace(const Rect &area, std::vector<CacheLine> lines)
{
    std::erase_if(m_lines, [&](const CacheLine &l) { return contains(area, l.bounds); });
    add(std::move(lines));
}

void TextCache::add(std::vector<CacheLine> lines)
{
    for (CacheLine &line : lines)
    {
        line.id = m_nextId++;
        line.state = LineState::Current;
        m_lines.push_back(std::move(line));
    }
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
    return n;
}

void TextCache::erase(const Rect &area)
{
    std::erase_if(m_lines, [&](const CacheLine &l) { return contains(area, l.bounds); });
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
    return n;
}

void TextCache::clear()
{
    m_lines.clear();
}

} // namespace Kaiwa::ScreenText
