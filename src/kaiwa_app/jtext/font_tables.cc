/**
 * @file font_tables.cc
 * @brief Reading cmap, GSUB `vert`, vmtx and the metrics headers (spec 025, R12).
 */

#include "font_tables.hpp"

#include "metrics/profiler.hpp"

#include <algorithm>

namespace JText
{
namespace
{

/// Big-endian reads with bounds: out of range reads as 0 and marks the
/// reader bad, so a truncated table fails the parse instead of the process.
class Reader
{
  public:
    explicit Reader(std::span<const uint8_t> bytes) : bytes_(bytes)
    {
    }

    uint16_t u16(std::size_t at)
    {
        if (at + 2 > bytes_.size())
        {
            bad_ = true;
            return 0;
        }
        return static_cast<uint16_t>((bytes_[at] << 8) | bytes_[at + 1]);
    }
    int16_t s16(std::size_t at)
    {
        return static_cast<int16_t>(u16(at));
    }
    uint32_t u32(std::size_t at)
    {
        return (static_cast<uint32_t>(u16(at)) << 16) | u16(at + 2);
    }
    bool bad() const
    {
        return bad_;
    }

  private:
    std::span<const uint8_t> bytes_;
    bool bad_ = false;
};

struct Table
{
    uint32_t offset = 0;
    uint32_t length = 0;
};

constexpr uint32_t tag(const char (&t)[5])
{
    return (static_cast<uint32_t>(static_cast<uint8_t>(t[0])) << 24) |
           (static_cast<uint32_t>(static_cast<uint8_t>(t[1])) << 16) |
           (static_cast<uint32_t>(static_cast<uint8_t>(t[2])) << 8) | static_cast<uint32_t>(static_cast<uint8_t>(t[3]));
}

/// The glyphs a Coverage table lists, in coverage-index order.
std::vector<uint16_t> coverage(Reader &r, std::size_t at)
{
    std::vector<uint16_t> out;
    const uint16_t format = r.u16(at);
    if (format == 1)
    {
        const uint16_t count = r.u16(at + 2);
        out.reserve(count);
        for (uint16_t i = 0; i < count; ++i)
        {
            out.push_back(r.u16(at + 4 + std::size_t{2} * i));
        }
    }
    else if (format == 2)
    {
        const uint16_t ranges = r.u16(at + 2);
        for (uint16_t i = 0; i < ranges; ++i)
        {
            const std::size_t rec = at + 4 + std::size_t{6} * i;
            const uint16_t start = r.u16(rec);
            const uint16_t end = r.u16(rec + 2);
            const uint16_t startIndex = r.u16(rec + 4);
            if (out.size() < static_cast<std::size_t>(startIndex) + (end - start + 1u))
            {
                out.resize(static_cast<std::size_t>(startIndex) + (end - start + 1u));
            }
            for (uint32_t g = start; g <= end; ++g)
            {
                out[startIndex + (g - start)] = static_cast<uint16_t>(g);
            }
        }
    }
    return out;
}

/// One single-substitution subtable (lookup type 1) into @p map; glyphs a
/// previous subtable of the same lookup covered keep that answer.
void singleSubstitution(Reader &r, std::size_t at, std::unordered_map<uint16_t, uint16_t> &map)
{
    const uint16_t format = r.u16(at);
    const std::vector<uint16_t> covered = coverage(r, at + r.u16(at + 2));
    if (format == 1)
    {
        const auto delta = static_cast<int16_t>(r.u16(at + 4));
        for (const uint16_t g : covered)
        {
            map.emplace(g, static_cast<uint16_t>(g + delta));
        }
    }
    else if (format == 2)
    {
        const uint16_t count = r.u16(at + 4);
        for (std::size_t i = 0; i < covered.size() && i < count; ++i)
        {
            map.emplace(covered[i], r.u16(at + 6 + 2 * i));
        }
    }
}

/// The lookups @p feature runs for Japanese text, as a shaper picks them:
/// the `kana` script (else `hani`, else `DFLT`), its `JAN ` language system
/// (else the script's default), that system's features with the tag. A font
/// without such a script: every feature record with the tag.
std::vector<uint16_t> lookupsFor(Reader &r, uint32_t gsub, uint32_t feature)
{
    const uint32_t scripts = gsub + r.u16(gsub + 4);
    const uint32_t features = gsub + r.u16(gsub + 6);
    std::vector<uint16_t> featureIndices;
    bool found = false;
    for (const uint32_t script : {tag("kana"), tag("hani"), tag("DFLT")})
    {
        const uint16_t count = r.u16(scripts);
        for (uint16_t s = 0; s < count && !found; ++s)
        {
            const std::size_t rec = scripts + 2 + 6u * s;
            if (r.u32(rec) != script)
            {
                continue;
            }
            const uint32_t table = scripts + r.u16(rec + 4);
            uint32_t langSys = r.u16(table) != 0 ? table + r.u16(table) : 0;
            const uint16_t langs = r.u16(table + 2);
            for (uint16_t l = 0; l < langs; ++l)
            {
                const std::size_t lrec = table + 4 + 6u * l;
                if (r.u32(lrec) == tag("JAN "))
                {
                    langSys = table + r.u16(lrec + 4);
                }
            }
            if (langSys == 0)
            {
                continue;
            }
            found = true;
            const uint16_t required = r.u16(langSys + 2);
            if (required != 0xFFFF)
            {
                featureIndices.push_back(required);
            }
            const uint16_t n = r.u16(langSys + 4);
            for (uint16_t i = 0; i < n; ++i)
            {
                featureIndices.push_back(r.u16(langSys + 6 + 2u * i));
            }
        }
        if (found)
        {
            break;
        }
    }
    const uint16_t featureCount = r.u16(features);
    if (!found)
    {
        for (uint16_t f = 0; f < featureCount; ++f)
        {
            featureIndices.push_back(f);
        }
    }
    std::vector<uint16_t> lookups;
    for (const uint16_t f : featureIndices)
    {
        if (f >= featureCount)
        {
            continue;
        }
        const std::size_t rec = features + 2 + 6u * f;
        if (r.u32(rec) != feature)
        {
            continue;
        }
        const std::size_t table = features + r.u16(rec + 4);
        const uint16_t n = r.u16(table + 2);
        for (uint16_t i = 0; i < n; ++i)
        {
            lookups.push_back(r.u16(table + 4 + std::size_t{2} * i));
        }
    }
    std::sort(lookups.begin(), lookups.end());
    lookups.erase(std::unique(lookups.begin(), lookups.end()), lookups.end());
    return lookups;
}

/// Each glyph through @p lookups in LookupList order (single substitutions
/// only; lookup type 7 followed to its type-1 subtable): source to final.
std::vector<std::pair<uint16_t, uint16_t>> applyLookups(Reader &r, uint32_t gsub, const std::vector<uint16_t> &indices)
{
    const uint32_t lookups = gsub + r.u16(gsub + 8);
    std::vector<std::unordered_map<uint16_t, uint16_t>> passes;
    const uint16_t lookupCount = r.u16(lookups);
    for (const uint16_t index : indices)
    {
        if (index >= lookupCount)
        {
            continue;
        }
        const std::size_t lookup = lookups + r.u16(lookups + 2 + 2u * index);
        const uint16_t type = r.u16(lookup);
        const uint16_t subtables = r.u16(lookup + 4);
        std::unordered_map<uint16_t, uint16_t> pass;
        for (uint16_t s = 0; s < subtables; ++s)
        {
            std::size_t sub = lookup + r.u16(lookup + 6 + std::size_t{2} * s);
            uint16_t subType = type;
            if (type == 7) // Extension: the real subtable further on
            {
                subType = r.u16(sub + 2);
                sub += r.u32(sub + 4);
            }
            if (subType == 1)
            {
                singleSubstitution(r, sub, pass);
            }
        }
        passes.push_back(std::move(pass));
    }
    std::vector<uint16_t> sources;
    for (const auto &pass : passes)
    {
        for (const auto &[from, to] : pass)
        {
            sources.push_back(from);
        }
    }
    std::sort(sources.begin(), sources.end());
    sources.erase(std::unique(sources.begin(), sources.end()), sources.end());
    std::vector<std::pair<uint16_t, uint16_t>> out;
    for (const uint16_t source : sources)
    {
        uint16_t glyph = source;
        for (const auto &pass : passes)
        {
            if (const auto it = pass.find(glyph); it != pass.end())
            {
                glyph = it->second;
            }
        }
        if (glyph != source)
        {
            out.emplace_back(source, glyph);
        }
    }
    return out;
}

} // namespace

std::optional<FontTables> FontTables::read(std::span<const uint8_t> bytes)
{
    RECORD_CALL();
    Reader r(bytes);
    const uint16_t tableCount = r.u16(4);
    std::unordered_map<uint32_t, Table> tables;
    for (uint16_t i = 0; i < tableCount; ++i)
    {
        const std::size_t rec = 12 + 16u * i;
        tables[r.u32(rec)] = {r.u32(rec + 8), r.u32(rec + 12)};
    }
    const auto find = [&](const char (&t)[5]) -> std::optional<Table>
    {
        const auto it = tables.find(tag(t));
        return it == tables.end() ? std::nullopt : std::optional<Table>(it->second);
    };
    const auto cmap = find("cmap");
    if (r.bad() || !cmap)
    {
        return std::nullopt;
    }

    FontTables out;
    if (const auto head = find("head"))
    {
        out.unitsPerEm_ = r.u16(head->offset + 18);
    }
    if (const auto maxp = find("maxp"))
    {
        out.glyphCount_ = r.u16(maxp->offset + 4);
    }
    if (const auto hhea = find("hhea"))
    {
        out.ascender_ = r.s16(hhea->offset + 4);
        out.descender_ = r.s16(hhea->offset + 6);
    }
    if (const auto os2 = find("OS/2"))
    {
        out.typoAscender_ = r.s16(os2->offset + 68);
        out.typoDescender_ = r.s16(os2->offset + 70);
    }

    // ── cmap: the full-repertoire subtable if there is one, else the BMP one.
    {
        const uint32_t base = cmap->offset;
        const uint16_t count = r.u16(base + 2);
        uint32_t format12 = 0;
        uint32_t format4 = 0;
        for (uint16_t i = 0; i < count; ++i)
        {
            const std::size_t rec = base + 4 + 8u * i;
            const uint16_t platform = r.u16(rec);
            const uint16_t encoding = r.u16(rec + 2);
            const uint32_t sub = base + r.u32(rec + 4);
            const uint16_t format = r.u16(sub);
            const bool unicode = platform == 0 || (platform == 3 && (encoding == 1 || encoding == 10));
            if (unicode && format == 12 && format12 == 0)
            {
                format12 = sub;
            }
            else if (unicode && format == 4 && format4 == 0)
            {
                format4 = sub;
            }
        }
        if (format12 != 0)
        {
            const uint32_t groups = r.u32(format12 + 12);
            out.cmap_.reserve(groups);
            for (uint32_t g = 0; g < groups; ++g)
            {
                const std::size_t rec = format12 + 16 + 12u * g;
                out.cmap_.push_back({r.u32(rec), r.u32(rec + 4), r.u32(rec + 8)});
            }
        }
        else if (format4 != 0)
        {
            const uint16_t segments = r.u16(format4 + 6) / 2;
            const std::size_t ends = format4 + 14;
            const std::size_t starts = ends + std::size_t{2} * segments + 2;
            const std::size_t deltas = starts + std::size_t{2} * segments;
            const std::size_t rangeOffsets = deltas + std::size_t{2} * segments;
            for (uint16_t s = 0; s < segments; ++s)
            {
                const uint16_t end = r.u16(ends + std::size_t{2} * s);
                const uint16_t start = r.u16(starts + std::size_t{2} * s);
                const uint16_t delta = r.u16(deltas + std::size_t{2} * s);
                const std::size_t rangeAt = rangeOffsets + std::size_t{2} * s;
                const uint16_t rangeOffset = r.u16(rangeAt);
                for (uint32_t c = start; c <= end && c != 0xFFFF; ++c)
                {
                    uint16_t glyph = 0;
                    if (rangeOffset == 0)
                    {
                        glyph = static_cast<uint16_t>(c + delta);
                    }
                    else
                    {
                        glyph = r.u16(rangeAt + rangeOffset + std::size_t{2} * (c - start));
                        glyph = glyph == 0 ? 0 : static_cast<uint16_t>(glyph + delta);
                    }
                    if (glyph == 0)
                    {
                        continue;
                    }
                    if (!out.cmap_.empty() && out.cmap_.back().last + 1 == c &&
                        out.cmap_.back().glyph + (c - out.cmap_.back().first) == glyph)
                    {
                        out.cmap_.back().last = c;
                    }
                    else
                    {
                        out.cmap_.push_back({c, c, glyph});
                    }
                }
            }
        }
        std::sort(out.cmap_.begin(), out.cmap_.end(), [](const Range &a, const Range &b) { return a.first < b.first; });
    }

    // ── GSUB: `vert` and `locl`, as a shaper selects them for Japanese.
    if (const auto gsub = find("GSUB"))
    {
        out.vertList_ = applyLookups(r, gsub->offset, lookupsFor(r, gsub->offset, tag("vert")));
        out.loclList_ = applyLookups(r, gsub->offset, lookupsFor(r, gsub->offset, tag("locl")));
        for (const auto &[from, to] : out.vertList_)
        {
            out.vert_[from] = to;
        }
        for (const auto &[from, to] : out.loclList_)
        {
            out.locl_[from] = to;
        }
    }

    // ── hmtx: long metrics, then glyphs sharing the last advance.
    const auto hhea = find("hhea");
    const auto hmtx = find("hmtx");
    if (hhea && hmtx && out.glyphCount_ > 0)
    {
        const uint16_t longs = r.u16(hhea->offset + 34);
        out.hmtx_.resize(out.glyphCount_);
        uint16_t lastAdvance = 0;
        for (uint16_t g = 0; g < out.glyphCount_; ++g)
        {
            if (g < longs)
            {
                lastAdvance = r.u16(hmtx->offset + 4u * g);
            }
            out.hmtx_[g] = lastAdvance;
        }
    }

    // ── vhea/vmtx: long metrics, then top bearings sharing the last advance.
    const auto vhea = find("vhea");
    const auto vmtx = find("vmtx");
    if (vhea && vmtx && out.glyphCount_ > 0)
    {
        const uint16_t longs = r.u16(vhea->offset + 34);
        out.vmtx_.resize(out.glyphCount_);
        uint16_t lastAdvance = 0;
        for (uint16_t g = 0; g < out.glyphCount_; ++g)
        {
            if (g < longs)
            {
                lastAdvance = r.u16(vmtx->offset + 4u * g);
                out.vmtx_[g] = {lastAdvance, r.s16(vmtx->offset + 4u * g + 2)};
            }
            else
            {
                out.vmtx_[g] = {lastAdvance, r.s16(vmtx->offset + 4u * longs + 2u * (g - longs))};
            }
        }
    }
    if (r.bad())
    {
        return std::nullopt;
    }
    return out;
}

uint16_t FontTables::glyphOf(uint32_t codepoint) const
{
    const auto it = std::upper_bound(cmap_.begin(), cmap_.end(), codepoint,
                                     [](uint32_t c, const Range &range) { return c < range.first; });
    if (it == cmap_.begin())
    {
        return 0;
    }
    const Range &range = *(it - 1);
    return codepoint <= range.last ? static_cast<uint16_t>(range.glyph + (codepoint - range.first)) : 0;
}

uint16_t FontTables::verticalOf(uint16_t glyph) const
{
    const auto it = vert_.find(glyph);
    return it == vert_.end() ? 0 : it->second;
}

uint16_t FontTables::localizedOf(uint16_t glyph) const
{
    const auto it = locl_.find(glyph);
    return it == locl_.end() ? 0 : it->second;
}

uint16_t FontTables::horizontalAdvance(uint16_t glyph) const
{
    return glyph < hmtx_.size() ? hmtx_[glyph] : unitsPerEm_;
}

VerticalMetrics FontTables::verticalMetrics(uint16_t glyph) const
{
    if (glyph < vmtx_.size())
    {
        return vmtx_[glyph];
    }
    return {unitsPerEm_, 0};
}

} // namespace JText
