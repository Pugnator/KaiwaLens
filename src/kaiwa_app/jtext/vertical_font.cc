/**
 * @file vertical_font.cc
 * @brief The browser's column rule over the font's tables (spec 025, R12).
 */

#include "vertical_font.hh"

#include "metrics/profiler.hh"
#include "vertical_orientation.hh"

#include <cstdint>
#include <algorithm>

namespace JText
{

std::optional<VerticalFont> VerticalFont::read(std::span<const uint8_t> bytes, uint32_t aliasBase)
{
    RECORD_CALL();
    auto tables = FontTables::read(bytes);
    if (!tables)
    {
        return std::nullopt;
    }
    VerticalFont out;
    out.tables_ = std::move(*tables);

    // Every designed vertical glyph, once, in glyph order, each given the
    // next code point the font leaves unmapped.
    std::vector<uint16_t> targets;
    for (const auto &[from, to] : out.tables_.verticalSubstitutions())
    {
        targets.push_back(to);
    }
    for (const auto &[from, to] : out.tables_.localizedSubstitutions())
    {
        targets.push_back(to);
    }
    std::sort(targets.begin(), targets.end());
    targets.erase(std::unique(targets.begin(), targets.end()), targets.end());
    uint32_t next = aliasBase;
    for (const uint16_t glyph : targets)
    {
        while (out.tables_.glyphOf(next) != 0)
        {
            ++next;
        }
        out.aliases_.emplace_back(next, glyph);
        out.aliasOf_[glyph] = next;
        ++next;
    }
    return out;
}

VerticalGlyph VerticalFont::glyph(uint32_t codepoint) const
{
    VerticalGlyph v;
    v.draw = codepoint;
    uint16_t glyph = tables_.glyphOf(codepoint);
    if (glyph == 0)
    {
        return v; // not in the font: upright, an em, placed by the line
    }
    const float upm = static_cast<float>(tables_.unitsPerEm());
    const auto drawAs = [&](uint16_t to)
    {
        if (const auto it = aliasOf_.find(to); it != aliasOf_.end())
        {
            v.draw = it->second;
            v.substituted = true;
            glyph = to;
        }
    };
    // Japanese forms first, as a browser applies `locl` to lang="ja" text:
    // the em dash becomes the full-width bar, a full em long.
    if (const uint16_t localized = tables_.localizedOf(glyph); localized != 0)
    {
        drawAs(localized);
    }
    const VerticalOrientation orientation = verticalOrientation(codepoint);
    const auto turned = [&]
    {
        v.rotate = true;
        v.advance = static_cast<float>(tables_.horizontalAdvance(glyph)) / upm; // its own width, turned
        return v;
    };
    if (orientation == VerticalOrientation::Rotated)
    {
        return turned();
    }
    // Upright or transformed: the font's vertical glyph where it has one,
    // as `text-orientation: mixed` applies `vert` to every upright glyph.
    if (const uint16_t vertical = tables_.verticalOf(glyph); vertical != 0)
    {
        drawAs(vertical);
    }
    else if (orientation == VerticalOrientation::TransformedRotated)
    {
        return turned();
    }
    const VerticalMetrics metrics = tables_.verticalMetrics(glyph);
    v.advance = static_cast<float>(metrics.advance) / upm;
    v.topBearing = tables_.hasVerticalMetrics() ? static_cast<float>(metrics.topBearing) / upm : -1.0f;
    return v;
}

std::string VerticalFont::japaneseForms(std::string_view utf8) const
{
    std::string out;
    bool changed = false;
    std::size_t i = 0;
    while (i < utf8.size())
    {
        const auto lead = static_cast<uint8_t>(utf8[i]);
        const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
        const std::string_view piece = utf8.substr(i, length);
        i += length;
        uint32_t alias = 0;
        if (const auto cps = codepoints(piece); cps.size() == 1)
        {
            if (const uint16_t localized = tables_.localizedOf(tables_.glyphOf(cps.front())); localized != 0)
            {
                if (const auto it = aliasOf_.find(localized); it != aliasOf_.end())
                {
                    alias = it->second;
                }
            }
        }
        if (alias == 0)
        {
            out.append(piece);
            continue;
        }
        changed = true;
        // An alias is in the Private Use Area: three bytes.
        out += static_cast<char>(0xE0 | (alias >> 12));
        out += static_cast<char>(0x80 | ((alias >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (alias & 0x3F));
    }
    return changed ? out : std::string(utf8);
}

float VerticalFont::emOfSize() const
{
    const float line = static_cast<float>(tables_.ascender() - tables_.descender());
    return line > 0.0f ? static_cast<float>(tables_.unitsPerEm()) / line : 1.0f;
}

float VerticalFont::emCentreOfSize() const
{
    const float line = static_cast<float>(tables_.ascender() - tables_.descender());
    if (line <= 0.0f)
    {
        return 0.5f;
    }
    const float centre =
        (static_cast<float>(tables_.typoAscender()) + static_cast<float>(tables_.typoDescender())) * 0.5f;
    return (static_cast<float>(tables_.ascender()) - centre) / line;
}

} // namespace JText
