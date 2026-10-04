/**
 * @file jmdict_surfaces.hh
 * @brief Every JMdict surface with its entries, from the corpus's engine
 * tables (spec 038, contracts/engine-tables.md, `jmdict.surfaces`).
 *
 * Every keb and every reb, sorted by their UTF-8 bytes, each with the
 * entries id_by_kanji and id_by_reading answer for it, in their order: an
 * irregular or outdated form last, a prioritised one first, then the entry
 * id as the corpus stores it (text). Derived when the corpus is built; read
 * at start in place of the 1.1 s the tokenizer spent collecting the surfaces
 * by SQL.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace SQLite
{
class Database;
}

namespace Search
{
struct JmdictSurfaces
{
    std::string chars;                    ///< the surfaces, packed, sorted
    std::vector<std::uint32_t> starts;    ///< surface i is chars[starts[i], starts[i + 1])
    std::vector<std::uint32_t> kanjiAt;   ///< surface i's kanji-form entries are kanjiIds[kanjiAt[i], kanjiAt[i + 1])
    std::vector<std::uint32_t> kanjiIds;  ///< in id_by_kanji's order
    std::vector<std::uint32_t> readingAt; ///< likewise for its reading-form entries
    std::vector<std::uint32_t> readingIds;

    std::size_t size() const
    {
        return starts.empty() ? 0 : starts.size() - 1;
    }
    std::string_view at(std::size_t i) const
    {
        return std::string_view(chars).substr(starts[i], starts[i + 1] - starts[i]);
    }
    /// The index of @p surface, or nothing when JMdict has no such keb or reb.
    std::optional<std::size_t> find(std::string_view surface) const;
    /// The surfaces among the first 1 to @p maxCodepoints codepoints of
    /// @p text, shortest first, as (length in codepoints, index): one walk,
    /// each search starting where the last ended, as UniDic's index is
    /// walked; it stops where no surface starts with the prefix.
    std::vector<std::pair<std::size_t, std::size_t>> prefixes(std::string_view text, std::size_t maxCodepoints) const;
    std::span<const std::uint32_t> kanjiEntries(std::size_t i) const
    {
        return std::span<const std::uint32_t>(kanjiIds).subspan(kanjiAt[i], kanjiAt[i + 1] - kanjiAt[i]);
    }
    std::span<const std::uint32_t> readingEntries(std::size_t i) const
    {
        return std::span<const std::uint32_t>(readingIds).subspan(readingAt[i], readingAt[i + 1] - readingAt[i]);
    }

    /// The blob of @p db's KanjiElement and ReadElement, for the engine
    /// tables; empty when JMdict is not in the corpus.
    static std::string derive(SQLite::Database &db);
    /// The map a blob holds; throws std::runtime_error on a damaged blob.
    static std::shared_ptr<const JmdictSurfaces> fromBlob(std::string_view bytes);
};
} // namespace Search
