/**
 * @file unidic_unknown.hh
 * @brief What a word the dictionary does not have costs, by its characters'
 *        class (spec 034, contracts/unknown-words.md).
 *
 * UniDic's unk.def gives, for each character class (KATAKANA, ALPHA, ...),
 * the rows an unknown word of that class may take: its left and right
 * contexts, its cost, and its part of speech. They are dictionary data,
 * tied to UniDic's context ids as the joining costs are, so the corpus
 * build copies them into the published corpus (UniDicUnknown); which
 * characters are of which class is a language rule and lives in Lua
 * (src/kaiwa_core/lua/analysis/char_classes.lua).
 */
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "kaiwa_api.hh"

namespace SQLite
{
class Database;
}

namespace DictManagement::UnknownWords
{
/// One row of unk.def.
struct KAIWA_API Row
{
    std::string className; ///< the character class, as char_classes.lua names it
    std::int32_t leftId = 0;
    std::int32_t rightId = 0;
    std::int32_t cost = 0;
    std::string pos; ///< the part-of-speech fields joined by '-', '*' left out (名詞-普通名詞-一般)
};

/// The rows of unk.def's text: `CLASS,left,right,cost,pos1,...,pos6` a line.
/// A malformed line is skipped and counted in @p skipped.
KAIWA_API std::vector<Row> parse(std::string_view text, std::size_t *skipped = nullptr);

/// Replace UniDicUnknown in @p db with @p rows. False on an SQL error.
KAIWA_API bool write(SQLite::Database &db, const std::vector<Row> &rows);

/// The rows of UniDicUnknown in @p db; empty when the table is absent.
KAIWA_API std::vector<Row> read(SQLite::Database &db);
} // namespace DictManagement::UnknownWords
