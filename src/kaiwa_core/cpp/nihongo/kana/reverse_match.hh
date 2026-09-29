/// @file reverse_match.hh
/// @brief Back from a transliteration to kana, by rule rather than by a hash
/// map's order.
///
/// The romaji and kiriji tables map kana to text, and two kana can share a
/// text: じ and ぢ are both "ji" and "дзи", ず and づ both "zu" and "дзу". The
/// way back took the first entry an unordered_map yielded, so the answer was
/// the library's iteration order: じ with libstdc++, ぢ with libc++ (found by
/// the macOS build, spec 028). A text that matches a longer entry and a
/// shorter one depended on the same order.
#pragma once

#include <cstddef>
#include <string>

namespace KanaProc
{

/// The entry of @p table whose text starts @p text at @p pos, or nullptr: the
/// longest such text, and among texts of one length the kana first in gojūon
/// order, which is the order Unicode encodes kana in (so the ざ row's じ and ず
/// come back, not the だ row's ぢ and づ).
template <typename Map>
const typename Map::value_type *reverseMatch(const Map &table, const std::u32string &text, std::size_t pos)
{
    const typename Map::value_type *best = nullptr;
    for (const auto &entry : table)
    {
        const std::u32string &written = entry.second;
        if (written.empty() || text.compare(pos, written.size(), written) != 0)
        {
            continue;
        }
        if (best == nullptr || written.size() > best->second.size() ||
            (written.size() == best->second.size() && entry.first < best->first))
        {
            best = &entry;
        }
    }
    return best;
}

} // namespace KanaProc
