#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include "kaiwa_api.hh"

namespace SQLite
{
class Database;
}

namespace Nihongo::TatoebaSubstring
{
// A replaced source table loses its triggers. Never use a surviving stale
// catalogue before ensureIndexes has rebuilt it for the new source.
inline constexpr const char ReadySQL[] =
    "SELECT COUNT(*)=4 FROM sqlite_master WHERE "
    "(type='table' AND name='TatoebaWrittenForms') OR "
    "(type='index' AND tbl_name='TatoebaIndices' AND name='idx_tatoeba_indices_as_written') OR "
    "(type='trigger' AND tbl_name='TatoebaIndices' AND name IN "
    "('tatoeba_written_forms_insert','tatoeba_written_forms_update'));";

/// Same ordered rows as as_written LIKE pattern, including duplicates.
/// Uses optional distinct-value lookup data; absent/stale lookup data and
/// wildcard-only patterns retain the original scan. No tokenizer required.
KAIWA_API std::vector<uint32_t> writtenFormIds(SQLite::Database &db, const std::string &pattern, bool onlyGood);
/// Reading/plain wildcard catalogues preserve source flags, duplicate rows and order.
KAIWA_API bool wordIndexReady(SQLite::Database &db, bool reading);
KAIWA_API std::vector<uint32_t> wordIds(SQLite::Database &db, const std::string &pattern, bool onlyGood, bool reading);
/// Derived sentence indexes are invalidated by source edits and rebuilt on open.
KAIWA_API bool sentenceIndexReady(SQLite::Database &db, bool english);
/// Optional exact lookup is valid only for integer-affinity, integer-valued IDs.
KAIWA_API bool exactSentenceIndexReady(SQLite::Database &db);
/// Original membership SQL when optional indexes/schema validation are absent.
KAIWA_API const char *exactSentenceSQL(SQLite::Database &db);
/// Optional SQL candidate filter, using the same bound LIKE pattern. Short or
/// invalid patterns and absent/stale indexes return an empty clause (scan).
KAIWA_API std::string sentenceConstraint(SQLite::Database &db, bool english, const std::string &pattern,
                                         const std::string &rowid, int parameter);
} // namespace Nihongo::TatoebaSubstring
