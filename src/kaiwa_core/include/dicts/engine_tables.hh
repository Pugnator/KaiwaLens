/**
 * @file engine_tables.hh
 * @brief The engine's tables, shipped inside the corpus (spec 038 US3,
 * contracts/engine-tables.md).
 *
 * The analyser's surface index and the dictionary's surface map were built
 * from the corpus at every start - 4.7 s and 1.1 s on the owner's PC - though
 * the corpus changes only when it is republished. An import of UniDic or
 * JMdict derives them (and `kaiwa_cli dict derive-tables` on request),
 * publication checks them (`kaiwa_cli dict make-corpus`), and they are
 * stored as blobs in the table `EngineTables`; the engine loads them and
 * never derives them. A corpus that holds the dictionaries but not usable
 * tables is refused by name (owner, 2026-10-04: "What may ship tables
 * together, the corpus won't change significantly enough").
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace SQLite
{
class Database;
}

namespace DictManagement::EngineTables
{
/// The format these functions write and read.
inline constexpr int32_t kFormat = 1;

inline constexpr std::string_view kManifest = "manifest";
inline constexpr std::string_view kUniDicSurfaces = "unidic.surfaces";
inline constexpr std::string_view kJmdictSurfaces = "jmdict.surfaces";

/// Whether @p db holds the dictionaries the tables are derived from
/// (UniDic, JMdict): a corpus without them needs no tables.
KAIWA_API bool needed(SQLite::Database &db);

/// Why the tables in @p db cannot be used, or empty when they can: the
/// table or a row missing, another format, or the dictionaries changed since
/// the tables were derived (each source table's highest rowid, recorded in
/// the manifest).
KAIWA_API std::string whyUnusable(SQLite::Database &db);

/// The blob @p name, or nothing when the table or the row is absent.
KAIWA_API std::optional<std::string> read(SQLite::Database &db, std::string_view name);

/// Derive every table from the dictionaries in @p db, write them (replacing
/// any), and read them back; false with @p why when that fails. Minutes are
/// not spent: about 10 s on the full corpus.
KAIWA_API bool derive(SQLite::Database &db, std::string &why);

/// For the corpus file at @p path: why it cannot be used by this engine,
/// or empty when it can (it needs no tables, or its tables are usable).
/// Opens the file read-only for the question and closes it.
KAIWA_API std::string corpusRefusal(const std::string &path);

/// The message a reader is shown for @p reason: what is wrong and what to
/// do (fetch the published corpus, or derive the tables for one built here).
KAIWA_API std::string refusalMessage(const std::string &reason);
} // namespace DictManagement::EngineTables
