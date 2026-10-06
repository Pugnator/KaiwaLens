/**
 * @file jmdict_surfaces.cc
 * @brief Every JMdict surface with its entries (spec 038).
 */

#include "jmdict_surfaces.hh"

#include "corpus/blob_io.hh"

#include <cstdint>
#include <SQLiteCpp/SQLiteCpp.h>

#include <algorithm>
#include <map>
#include <stdexcept>
#include <tuple>

namespace Search
{
namespace
{
constexpr std::string_view kMagic = "KLJ1";
constexpr std::uint32_t kFormat = 1;

/// One form of one entry, ranked as id_by_kanji and id_by_reading rank.
struct Form
{
    int32_t irregular = 0;     ///< ke_inf / re_inf set: last
    int32_t unprioritised = 0; ///< ke_pri / re_pri empty: after the prioritised
    std::string entryText;     ///< the entry id as the corpus stores it; ties sort as text, as the SQL does
    std::uint32_t entry = 0;

    bool operator<(const Form &o) const
    {
        return std::tie(irregular, unprioritised, entryText) < std::tie(o.irregular, o.unprioritised, o.entryText);
    }
};

/// surface -> its forms, for one of the two tables.
std::map<std::string, std::vector<Form>> collect(SQLite::Database &db, const char *sql)
{
    std::map<std::string, std::vector<Form>> out;
    SQLite::Statement stmt(db, sql);
    while (stmt.executeStep())
    {
        std::string surface = stmt.getColumn(0).getString();
        if (surface.empty())
        {
            continue;
        }
        Form form;
        form.entryText = stmt.getColumn(1).getString();
        form.entry = static_cast<std::uint32_t>(stmt.getColumn(1).getInt());
        form.irregular = stmt.getColumn(2).getString().empty() ? 0 : 1;
        form.unprioritised = stmt.getColumn(3).getString().empty() ? 1 : 0;
        out[std::move(surface)].push_back(std::move(form));
    }
    for (auto &[surface, forms] : out)
    {
        std::stable_sort(forms.begin(), forms.end());
    }
    return out;
}
} // namespace

std::optional<std::size_t> JmdictSurfaces::find(std::string_view surface) const
{
    std::size_t lo = 0;
    std::size_t hi = size();
    while (lo < hi)
    {
        const std::size_t mid = lo + (hi - lo) / 2;
        if (at(mid) < surface)
        {
            lo = mid + 1;
        }
        else
        {
            hi = mid;
        }
    }
    if (lo < size() && at(lo) == surface)
    {
        return lo;
    }
    return std::nullopt;
}

std::vector<std::pair<std::size_t, std::size_t>> JmdictSurfaces::prefixes(std::string_view text,
                                                                          std::size_t maxCodepoints) const
{
    std::vector<std::pair<std::size_t, std::size_t>> out;
    std::size_t bytes = 0;
    std::size_t from = 0;
    for (std::size_t length = 1; length <= maxCodepoints && bytes < text.size(); ++length)
    {
        const auto lead = static_cast<uint8_t>(text[bytes]);
        bytes = std::min(text.size(), bytes + (lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1));
        const std::string_view prefix = text.substr(0, bytes);
        std::size_t lo = from;
        std::size_t hi = size();
        while (lo < hi)
        {
            const std::size_t mid = lo + (hi - lo) / 2;
            if (at(mid) < prefix)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        if (lo == size() || !at(lo).starts_with(prefix))
        {
            break; // no surface starts with it, so none with a longer one
        }
        if (at(lo) == prefix)
        {
            out.emplace_back(length, lo);
        }
        from = lo;
    }
    return out;
}

std::string JmdictSurfaces::derive(SQLite::Database &db)
{
    const auto kanji = collect(db, "SELECT keb, entry_id, COALESCE(ke_inf,''), COALESCE(ke_pri,'') FROM KanjiElement;");
    const auto reading =
        collect(db, "SELECT reb, entry_id, COALESCE(re_inf,''), COALESCE(re_pri,'') FROM ReadElement;");
    if (kanji.empty() && reading.empty())
    {
        return {};
    }

    // The union of both, in byte order (std::map's std::string order).
    std::vector<std::string_view> surfaces;
    surfaces.reserve(kanji.size() + reading.size());
    for (const auto &[surface, forms] : kanji)
    {
        surfaces.emplace_back(surface);
    }
    for (const auto &[surface, forms] : reading)
    {
        surfaces.emplace_back(surface);
    }
    std::sort(surfaces.begin(), surfaces.end());
    surfaces.erase(std::unique(surfaces.begin(), surfaces.end()), surfaces.end());

    JmdictSurfaces map;
    map.starts.reserve(surfaces.size() + 1);
    map.kanjiAt.reserve(surfaces.size() + 1);
    map.readingAt.reserve(surfaces.size() + 1);
    for (const std::string_view surface : surfaces)
    {
        map.starts.push_back(static_cast<std::uint32_t>(map.chars.size()));
        map.chars += surface;
        map.kanjiAt.push_back(static_cast<std::uint32_t>(map.kanjiIds.size()));
        if (const auto it = kanji.find(std::string(surface)); it != kanji.end())
        {
            for (const Form &form : it->second)
            {
                map.kanjiIds.push_back(form.entry);
            }
        }
        map.readingAt.push_back(static_cast<std::uint32_t>(map.readingIds.size()));
        if (const auto it = reading.find(std::string(surface)); it != reading.end())
        {
            for (const Form &form : it->second)
            {
                map.readingIds.push_back(form.entry);
            }
        }
    }
    map.starts.push_back(static_cast<std::uint32_t>(map.chars.size()));
    map.kanjiAt.push_back(static_cast<std::uint32_t>(map.kanjiIds.size()));
    map.readingAt.push_back(static_cast<std::uint32_t>(map.readingIds.size()));

    DictManagement::Blob::Writer w;
    w.text(kMagic);
    w.value<std::uint32_t>(kFormat);
    w.value<std::uint32_t>(static_cast<std::uint32_t>(map.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(map.chars.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(map.kanjiIds.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(map.readingIds.size()));
    w.text(map.chars);
    w.array(map.starts);
    w.array(map.kanjiAt);
    w.array(map.kanjiIds);
    w.array(map.readingAt);
    w.array(map.readingIds);
    return std::move(w.bytes());
}

std::shared_ptr<const JmdictSurfaces> JmdictSurfaces::fromBlob(std::string_view bytes)
{
    DictManagement::Blob::Reader r(bytes);
    r.expectMagic(kMagic);
    if (r.value<std::uint32_t>() != kFormat)
    {
        throw std::runtime_error("jmdict.surfaces: another format");
    }
    const auto n = r.value<std::uint32_t>();
    const auto nChars = r.value<std::uint32_t>();
    const auto nKanji = r.value<std::uint32_t>();
    const auto nReading = r.value<std::uint32_t>();
    auto map = std::make_shared<JmdictSurfaces>();
    map->chars = r.text(nChars);
    map->starts = r.array<std::uint32_t>(std::size_t{n} + 1);
    map->kanjiAt = r.array<std::uint32_t>(std::size_t{n} + 1);
    map->kanjiIds = r.array<std::uint32_t>(nKanji);
    map->readingAt = r.array<std::uint32_t>(std::size_t{n} + 1);
    map->readingIds = r.array<std::uint32_t>(nReading);
    if (!r.atEnd() || map->starts.back() != nChars || map->kanjiAt.back() != nKanji ||
        map->readingAt.back() != nReading)
    {
        throw std::runtime_error("jmdict.surfaces: the counts do not add up");
    }
    return map;
}
} // namespace Search
