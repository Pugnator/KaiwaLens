#include "dicts/engine_tables.hh"
#include "dicts/unidic_joins.hh"
#include "nihongo/unidic_search.hh"
#include "corpus/blob_io.hh"
#include "nihongo/unicode_convert.hh"
#include "kana_proc.hh"
#include <cstdint>
#include <SQLiteCpp/SQLiteCpp.h>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <algorithm>
#include <array>
#include <map>
#include <memory>
#include <mutex>
#include <numeric>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <tuple>
#include <unordered_map>
#include <vector>

namespace Search
{
// ========================================================================
// Lookup Methods
// ========================================================================

std::vector<uint32_t> UniDicSearch::id_by_surface(const std::string &word)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }
    std::vector<uint32_t> result;

    if (word.empty())
    {
        return result;
    }

    try
    {
        static constexpr const char SQL[] = "SELECT ID FROM UniDic WHERE surface = ? ORDER BY ID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);

        LOG_DEBUG("UniDicSearch::id_by_surface - Looking up surface '{}'", word);

        while (stmt.executeStep())
        {
            uint32_t id = stmt.getColumn("ID").getUInt();
            result.emplace_back(id);
        }

        LOG_DEBUG("UniDicSearch::id_by_surface - Found {} entries for '{}'", result.size(), word);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::id_by_surface", e);
        return std::vector<uint32_t>();
    }

    return result;
}

std::string UniDicSearch::accent_type_by_surface(const std::string &word, const std::string &reading)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }
    if (word.empty())
    {
        return std::string();
    }
    try
    {
        // Deliberately NOT through the statement cache: on a pre-#341 schema
        // the PREPARE itself throws (no accent_type column), which is an
        // expected state (#342) answered with "" — not an error to log per
        // call, and not a statement worth caching a failure for.
        // cost is stored as TEXT: ordered as text, 10000 sorts before 2453.
        //
        // The reading is matched against the pronunciation as well as the
        // lemma's reading: UniDic files 日本 under the lemma ニッポン, and
        // にほん is one of its pronunciations, accent 2 - matched on the lemma
        // alone, 日本 read にほん had no pitch line on the card (found by the
        // tour's TourMock.FactsMatchTheDictionaries, 2026-10-01). A row
        // pronounced exactly as asked comes first.
        const std::string byReading =
            reading.empty() ? std::string() : std::string(" AND (lemma_reading = ?2 OR pronunciation_form = ?2)");
        const std::string order =
            reading.empty() ? std::string(" ORDER BY ") : std::string(" ORDER BY (pronunciation_form = ?2) DESC, ");
        SQLite::Statement stmt(*base_->getDatabase(),
                               "SELECT accent_type FROM UniDic WHERE surface = ?1 AND accent_type IS NOT NULL "
                               "AND accent_type != '' AND accent_type != '*'" +
                                   byReading + order + "CAST(cost AS INTEGER) ASC, ID ASC LIMIT 1;");
        stmt.bind(1, word);
        if (!reading.empty())
        {
            // UniDic spells its readings in katakana; the card's is hiragana.
            stmt.bind(2, KanaProc::hiraganaToKatakana(reading));
        }
        if (stmt.executeStep())
        {
            return stmt.getColumn(0).getString();
        }
    }
    catch (const SQLite::Exception &) // NOLINT(bugprone-empty-catch) an expected state, not an error
    {                                 //-V565

        // Pre-accent schema: the column does not exist yet. Silent — the
        // settings window is where that state is surfaced (#342).
    }
    return std::string();
}

std::vector<uint32_t> UniDicSearch::id_by_lemma(const std::string &lemma)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }
    std::vector<uint32_t> result;

    if (lemma.empty())
    {
        return result;
    }

    try
    {
        static constexpr const char SQL[] = "SELECT ID FROM UniDic WHERE lemma = ? ORDER BY ID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, lemma);

        LOG_DEBUG("UniDicSearch::id_by_lemma - Looking up lemma '{}'", lemma);

        while (stmt.executeStep())
        {
            uint32_t id = stmt.getColumn("ID").getUInt();
            result.emplace_back(id);
        }

        LOG_DEBUG("UniDicSearch::id_by_lemma - Found {} entries for '{}'", result.size(), lemma);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::id_by_lemma", e);
        return std::vector<uint32_t>();
    }

    return result;
}

std::vector<uint32_t> UniDicSearch::lookup(const std::string &word)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }
    std::vector<uint32_t> result;

    if (word.empty())
    {
        return result;
    }

    try
    {
        // Search both surface and lemma columns (UNION for both inflected and dictionary forms)
        static constexpr const char SQL[] = "SELECT ID FROM UniDic WHERE surface = ? OR lemma = ? ORDER BY ID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);
        stmt.bind(2, word);

        LOG_DEBUG("UniDicSearch::lookup - Looking up word '{}'", word);

        while (stmt.executeStep())
        {
            uint32_t id = stmt.getColumn("ID").getUInt();
            result.emplace_back(id);
        }

        LOG_DEBUG("UniDicSearch::lookup - Found {} entries for '{}'", result.size(), word);
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::lookup", e);
        return std::vector<uint32_t>();
    }

    return result;
}

// ========================================================================
// Data Accessors
// ========================================================================

std::string UniDicSearch::surface_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT surface FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("surface").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::surface_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::lemma_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT lemma FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("lemma").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::lemma_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::lemma_reading_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT lemma_reading FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("lemma_reading").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::lemma_reading_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::pos1_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT POS1 FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("POS1").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::pos1_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::pos2_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT POS2 FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("POS2").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::pos2_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::pos3_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT POS3 FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("POS3").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::pos3_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::pos4_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT POS4 FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("POS4").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::pos4_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::conjugation_type_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT conjugation_type FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("conjugation_type").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::conjugation_type_by_id", e);
    }

    return ""; // Empty string if not found
}

std::string UniDicSearch::conjugation_form_by_id(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    try
    {
        static constexpr const char SQL[] = "SELECT conjugation_form FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            return stmt.getColumn("conjugation_form").getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::conjugation_form_by_id", e);
    }

    return ""; // Empty string if not found
}

// ========================================================================
// Convenience Methods
// ========================================================================

UniDicEntry UniDicSearch::get_entry(uint32_t id)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    UniDicEntry entry{};
    entry.id = id;
    entry.found = false;

    try
    {
        // Retrieve all relevant fields in a single query for efficiency
        static constexpr const char SQL[] = "SELECT surface, lemma, lemma_reading, POS1, POS2, POS3, POS4, "
                                            "conjugation_type, conjugation_form FROM UniDic WHERE ID = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);

        if (stmt.executeStep())
        {
            entry.surface = stmt.getColumn("surface").getString();
            entry.lemma = stmt.getColumn("lemma").getString();
            entry.lemma_reading = stmt.getColumn("lemma_reading").getString();
            entry.pos1 = stmt.getColumn("POS1").getString();
            entry.pos2 = stmt.getColumn("POS2").getString();
            entry.pos3 = stmt.getColumn("POS3").getString();
            entry.pos4 = stmt.getColumn("POS4").getString();
            entry.conjugation_type = stmt.getColumn("conjugation_type").getString();
            entry.conjugation_form = stmt.getColumn("conjugation_form").getString();
            entry.found = true;

            LOG_DEBUG("UniDicSearch::get_entry - Found entry {} - surface='{}', lemma='{}', POS1='{}'", id,
                      entry.surface, entry.lemma, entry.pos1);
        }
        else
        {
            LOG_DEBUG("UniDicSearch::get_entry - Entry {} not found", id);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::get_entry", e);
    }

    return entry;
}

UniDicEntry UniDicSearch::lookup_first(const std::string &word)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    LOG_DEBUG("UniDicSearch::lookup_first - Looking up '{}'", word);

    if (auto hit = lookupFirstCache_.get(word))
    {
        return *hit;
    }

    UniDicEntry entry{};
    entry.found = false;

    if (word.empty())
    {
        return entry;
    }

    try
    {
        static constexpr const char SQL[] = "SELECT ID, surface, lemma, lemma_reading, POS1, POS2, POS3, POS4, "
                                            "conjugation_type, conjugation_form "
                                            "FROM UniDic WHERE surface = ? OR lemma = ? "
                                            "ORDER BY (surface = ?) DESC, ID ASC LIMIT 1;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);
        stmt.bind(2, word);
        stmt.bind(3, word);

        if (stmt.executeStep())
        {
            entry.id = stmt.getColumn("ID").getUInt();
            entry.surface = stmt.getColumn("surface").getString();
            entry.lemma = stmt.getColumn("lemma").getString();
            entry.lemma_reading = stmt.getColumn("lemma_reading").getString();
            entry.pos1 = stmt.getColumn("POS1").getString();
            entry.pos2 = stmt.getColumn("POS2").getString();
            entry.pos3 = stmt.getColumn("POS3").getString();
            entry.pos4 = stmt.getColumn("POS4").getString();
            entry.conjugation_type = stmt.getColumn("conjugation_type").getString();
            entry.conjugation_form = stmt.getColumn("conjugation_form").getString();
            entry.found = true;

            LOG_DEBUG("UniDicSearch::lookup_first - Found entry (ID={}) surface='{}', lemma='{}', POS1='{}'", entry.id,
                      entry.surface, entry.lemma, entry.pos1);
        }
        else
        {
            LOG_DEBUG("UniDicSearch::lookup_first - No entries found for '{}'", word);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::lookup_first", e);
    }

    lookupFirstCache_.put(word, entry);
    return entry;
}

std::vector<UniDicMorpheme> UniDicSearch::common_prefix_morphemes(const std::string &text)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    std::vector<UniDicMorpheme> result;
    if (text.empty())
    {
        return result;
    }

    // Build the set of codepoint prefixes (bounded — UniDic morphemes are short).
    constexpr std::size_t kMaxMorphemeLen = 20;
    const std::u32string cp32 = UnicodeConvert::detail::utf8ToUtf32(text);
    const std::size_t limit = (cp32.size() < kMaxMorphemeLen) ? cp32.size() : kMaxMorphemeLen;
    if (limit == 0)
    {
        return result;
    }

    std::vector<std::string> prefixes;
    prefixes.reserve(limit);
    for (std::size_t len = 1; len <= limit; ++len)
    {
        prefixes.push_back(UnicodeConvert::detail::utf32ToUtf8(cp32.substr(0, len)));
    }

    try
    {
        // Per surface, take the lowest-cost row. SQLite fills the bare columns from
        // the row matching MIN() when an aggregate is present.
        std::string sql = "SELECT surface, lemma, lemma_reading, POS1, conjugation_type, conjugation_form, "
                          "MIN(CAST(cost AS INTEGER)) AS mcost FROM UniDic WHERE surface IN (";
        for (std::size_t i = 0; i < prefixes.size(); ++i)
        {
            sql += (i == 0) ? "?" : ",?";
        }
        sql += ") GROUP BY surface;";

        // NOTE: do NOT route this through stmtCache_. That cache is keyed by the
        // SQL *pointer*, which only works for static string literals. Here the SQL
        // is built in a local std::string whose buffer address is reused across
        // calls, so a pointer key would alias different queries and return stale
        // prepared statements (non-deterministic results). Prepare locally.
        SQLite::Statement stmt(*base_->getDatabase(), sql);
        for (std::size_t i = 0; i < prefixes.size(); ++i)
        {
            stmt.bind(static_cast<int32_t>(i + 1), prefixes[i]);
        }

        while (stmt.executeStep())
        {
            UniDicMorpheme m;
            m.surface = stmt.getColumn("surface").getString();
            m.lemma = stmt.getColumn("lemma").getString();
            m.lemma_reading = stmt.getColumn("lemma_reading").getString();
            m.pos1 = stmt.getColumn("POS1").getString();
            m.conjugation_type = stmt.getColumn("conjugation_type").getString();
            m.conjugation_form = stmt.getColumn("conjugation_form").getString();
            m.cost = stmt.getColumn("mcost").getInt();
            result.push_back(std::move(m));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::common_prefix_morphemes", e);
        return {};
    }

    return result;
}

std::optional<int32_t> UniDicSearch::surface_cost(const std::string &surface)
{
    RECORD_CALL();
    if (!available())
    {
        return {};
    }

    if (surface.empty())
    {
        return std::nullopt;
    }

    try
    {
        // Static literal, so the pointer-keyed statement cache is safe here —
        // unlike the built-per-call SQL in common_prefix_morphemes above.
        static constexpr const char SQL[] = "SELECT MIN(CAST(cost AS INTEGER)) AS mcost FROM UniDic WHERE surface = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, surface);

        if (stmt.executeStep() && !stmt.getColumn("mcost").isNull())
        {
            return stmt.getColumn("mcost").getInt();
        }
    }
    catch (const std::exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::surface_cost", e);
    }
    return std::nullopt;
}

std::vector<UniDicMorpheme> UniDicSearch::lemma_costs(const std::string &surface)
{
    RECORD_CALL();
    std::vector<UniDicMorpheme> lemmas;
    if (surface.empty() || !available())
    {
        return lemmas;
    }

    try
    {
        static constexpr const char SQL[] =
            "SELECT lemma, lemma_reading, MIN(CAST(cost AS INTEGER)) AS mcost FROM UniDic "
            "WHERE surface = ? GROUP BY lemma, lemma_reading ORDER BY mcost;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, surface);
        while (stmt.executeStep())
        {
            UniDicMorpheme lemma;
            lemma.surface = surface;
            lemma.lemma = stmt.getColumn("lemma").getString();
            lemma.lemma_reading = stmt.getColumn("lemma_reading").getString();
            lemma.cost = stmt.getColumn("mcost").getInt();
            lemmas.push_back(std::move(lemma));
        }
    }
    catch (const std::exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::lemma_costs", e);
    }
    return lemmas;
}

// ========================================================================
// Availability
// ========================================================================

bool UniDicSearch::available()
{
    RECORD_CALL();
    using namespace std::chrono_literals;
    const auto now = std::chrono::steady_clock::now();
    if (availability_ == Availability::Present)
    {
        return true;
    }
    if (availability_ == Availability::Absent && now - lastProbe_ < 30s)
    {
        return false;
    }

    lastProbe_ = now;
    bool present = false;
    try
    {
        // sqlite_master, not a query against the table: the question is
        // whether it exists, and asking it that way costs no exception.
        SQLite::Statement probe(*base_->getDatabase(),
                                "SELECT 1 FROM sqlite_master WHERE type='table' AND name='UniDic';");
        present = probe.executeStep();
    }
    catch (const std::exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::available", e);
    }

    const Availability previous = availability_;
    availability_ = present ? Availability::Present : Availability::Absent;
    if (!present && previous != Availability::Absent)
    {
        LOG_INFO("UniDic is not installed in this corpus; its lookups are skipped until it is imported\n");
    }
    else if (present && previous == Availability::Absent)
    {
        LOG_INFO("UniDic is now installed; its lookups are on\n");
    }
    return present;
}

// ========================================================================
// The lattice's index: every surface's lowest cost, in memory
// ========================================================================

/// Every UniDic surface with its lowest cost, packed into one buffer and
/// sorted by bytes, which is the order a prefix walk needs: a surface that
/// starts with P sorts right after P.
struct UniDicSearch::SurfaceCosts
{
    std::string chars;
    std::vector<std::uint32_t> starts; ///< Entry i is chars[starts[i], starts[i + 1]).
    std::vector<std::int32_t> costs;   ///< Entry i's lowest cost over all its rows.
    /// Entry i's distinct (left, right) contexts are rows[rowStarts[i], rowStarts[i + 1]),
    /// each at its lowest cost (spec 033). UniDic's ids and costs fit 16 bits, as MeCab's.
    struct Row
    {
        std::uint16_t left;
        std::uint16_t right;
        std::int16_t cost;
    };
    std::vector<std::uint32_t> rowStarts;
    std::vector<Row> rows;

    /// Row r's word, as morpheme_by_contexts answers it: the cheapest of the
    /// surface's UniDic rows with those contexts, the lowest ID among equals
    /// (spec 038). Indexes into `lexemes`, whose fields index `strings`.
    struct Lexeme
    {
        std::uint32_t lemma = 0;
        std::uint32_t reading = 0;
        std::uint32_t pos1 = 0;
        std::uint32_t conjugationType = 0;
        std::uint32_t conjugationForm = 0;
    };
    std::vector<std::uint32_t> rowLexemes;
    std::vector<Lexeme> lexemes;
    std::vector<std::uint32_t> stringStarts; ///< String i is strings[stringStarts[i], stringStarts[i + 1]).
    std::string strings;

    std::size_t size() const
    {
        return costs.size();
    }
    std::string_view at(std::size_t i) const
    {
        return std::string_view(chars).substr(starts[i], starts[i + 1] - starts[i]);
    }
    std::string_view text(std::uint32_t i) const
    {
        return std::string_view(strings).substr(stringStarts[i], stringStarts[i + 1] - stringStarts[i]);
    }
    /// The entry of @p surface, or nothing when UniDic has no such surface.
    std::optional<std::size_t> find(std::string_view surface) const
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
};

namespace
{
/// The indexes by corpus file: one per file a process opens, shared by
/// every UniDicSearch on it (the app has two DictSearch objects).
std::mutex g_surfaceCostsMutex;
std::map<std::string, std::shared_ptr<const UniDicSearch::SurfaceCosts>> g_surfaceCosts;
/// Corpus files whose index could not be read: said once, not per call.
std::set<std::string> g_surfaceCostsRefused;

constexpr std::string_view kSurfaceMagic = "KLS1";
constexpr std::uint32_t kSurfaceFormat = 1;

/// The surface index of @p db's UniDic, built as the engine used to build
/// it at start (spec 033), with each row's word (spec 038). Null when UniDic
/// is not in the corpus.
std::shared_ptr<UniDicSearch::SurfaceCosts> buildSurfaceCosts(SQLite::Database &db)
{
    using Costs = UniDicSearch::SurfaceCosts;
    struct Read
    {
        std::string surface;
        Costs::Row row;
        std::int64_t id = 0;
        std::uint32_t lexeme = 0;
    };
    std::vector<Read> rows;
    std::unordered_map<std::string, std::uint32_t> stringIndex;
    std::vector<std::string_view> strings; // into stringIndex's keys, which do not move
    const auto intern = [&](std::string s) -> std::uint32_t
    {
        const auto [it, added] = stringIndex.try_emplace(std::move(s), static_cast<std::uint32_t>(strings.size()));
        if (added)
        {
            strings.emplace_back(it->first);
        }
        return it->second;
    };
    std::map<std::array<std::uint32_t, 5>, std::uint32_t> lexemeIndex;
    std::vector<Costs::Lexeme> lexemes;
    // Every row; a surface's distinct contexts are kept at their lowest
    // cost below, and its own lowest cost (the MIN common_prefix_morphemes
    // takes) is the least of its rows'.
    SQLite::Statement stmt(db, "SELECT surface, CAST(left_id AS INTEGER), CAST(right_id AS INTEGER), "
                               "CAST(cost AS INTEGER), CAST(ID AS INTEGER), lemma, lemma_reading, POS1, "
                               "conjugation_type, conjugation_form FROM UniDic;");
    while (stmt.executeStep())
    {
        std::string surface = stmt.getColumn(0).getString();
        if (surface.empty())
        {
            continue;
        }
        const std::array<std::uint32_t, 5> key{
            intern(stmt.getColumn(5).getString()), intern(stmt.getColumn(6).getString()),
            intern(stmt.getColumn(7).getString()), intern(stmt.getColumn(8).getString()),
            intern(stmt.getColumn(9).getString())};
        const auto [lex, added] = lexemeIndex.try_emplace(key, static_cast<std::uint32_t>(lexemes.size()));
        if (added)
        {
            lexemes.push_back({key[0], key[1], key[2], key[3], key[4]});
        }
        rows.push_back({std::move(surface),
                        {static_cast<std::uint16_t>(stmt.getColumn(1).getInt()),
                         static_cast<std::uint16_t>(stmt.getColumn(2).getInt()),
                         static_cast<std::int16_t>(stmt.getColumn(3).getInt())},
                        stmt.getColumn(4).getInt64(),
                        lex->second});
    }
    if (rows.empty())
    {
        return nullptr;
    }
    // By surface, then contexts, then the row morpheme_by_contexts chose:
    // the cheapest, the lowest ID among equals. The first of each
    // (surface, left, right) is the one kept.
    std::sort(rows.begin(), rows.end(),
              [](const Read &a, const Read &b)
              {
                  return std::tie(a.surface, a.row.left, a.row.right, a.row.cost, a.id) <
                         std::tie(b.surface, b.row.left, b.row.right, b.row.cost, b.id);
              });
    auto index = std::make_shared<Costs>();
    const std::size_t bytes = std::accumulate(rows.begin(), rows.end(), std::size_t{0},
                                              [](std::size_t n, const Read &r) { return n + r.surface.size(); });
    index->chars.reserve(bytes);
    index->rows.reserve(rows.size());
    index->rowLexemes.reserve(rows.size());
    for (std::size_t i = 0; i < rows.size(); ++i)
    {
        const bool newSurface = i == 0 || rows[i].surface != rows[i - 1].surface;
        if (!newSurface && rows[i].row.left == rows[i - 1].row.left && rows[i].row.right == rows[i - 1].row.right)
        {
            continue; // a dearer row of the same contexts
        }
        if (newSurface)
        {
            index->starts.push_back(static_cast<std::uint32_t>(index->chars.size()));
            index->chars += rows[i].surface;
            index->costs.push_back(rows[i].row.cost);
            index->rowStarts.push_back(static_cast<std::uint32_t>(index->rows.size()));
        }
        index->costs.back() = std::min<std::int32_t>(index->costs.back(), rows[i].row.cost);
        index->rows.push_back(rows[i].row);
        index->rowLexemes.push_back(rows[i].lexeme);
    }
    index->starts.push_back(static_cast<std::uint32_t>(index->chars.size()));
    index->rowStarts.push_back(static_cast<std::uint32_t>(index->rows.size()));
    index->lexemes = std::move(lexemes);
    for (const std::string_view s : strings)
    {
        index->stringStarts.push_back(static_cast<std::uint32_t>(index->strings.size()));
        index->strings += s;
    }
    index->stringStarts.push_back(static_cast<std::uint32_t>(index->strings.size()));
    return index;
}

std::string surfaceCostsBlob(const UniDicSearch::SurfaceCosts &index)
{
    DictManagement::Blob::Writer w;
    w.text(kSurfaceMagic);
    w.value<std::uint32_t>(kSurfaceFormat);
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.chars.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.rows.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.lexemes.size()));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.stringStarts.size() - 1));
    w.value<std::uint32_t>(static_cast<std::uint32_t>(index.strings.size()));
    w.text(index.chars);
    w.array(index.starts);
    w.array(index.costs);
    w.array(index.rowStarts);
    std::vector<std::uint16_t> left, right;
    std::vector<std::int16_t> cost;
    left.reserve(index.rows.size());
    right.reserve(index.rows.size());
    cost.reserve(index.rows.size());
    for (const auto &row : index.rows)
    {
        left.push_back(row.left);
        right.push_back(row.right);
        cost.push_back(row.cost);
    }
    w.array(left);
    w.array(right);
    w.array(cost);
    w.array(index.rowLexemes);
    std::vector<std::uint32_t> fields;
    fields.reserve(index.lexemes.size() * 5);
    for (const auto &lex : index.lexemes)
    {
        fields.insert(fields.end(), {lex.lemma, lex.reading, lex.pos1, lex.conjugationType, lex.conjugationForm});
    }
    w.array(fields);
    w.array(index.stringStarts);
    w.text(index.strings);
    return std::move(w.bytes());
}

/// The index a `unidic.surfaces` blob holds; throws std::runtime_error on a
/// damaged blob.
std::shared_ptr<const UniDicSearch::SurfaceCosts> surfaceCostsFromBlob(std::string_view bytes)
{
    using Costs = UniDicSearch::SurfaceCosts;
    DictManagement::Blob::Reader r(bytes);
    r.expectMagic(kSurfaceMagic);
    if (r.value<std::uint32_t>() != kSurfaceFormat)
    {
        throw std::runtime_error("unidic.surfaces: another format");
    }
    const std::size_t n = r.value<std::uint32_t>();
    const std::size_t nChars = r.value<std::uint32_t>();
    const std::size_t nRows = r.value<std::uint32_t>();
    const std::size_t nLexemes = r.value<std::uint32_t>();
    const std::size_t nStrings = r.value<std::uint32_t>();
    const std::size_t nStringBytes = r.value<std::uint32_t>();
    auto index = std::make_shared<Costs>();
    index->chars = r.text(nChars);
    index->starts = r.array<std::uint32_t>(n + 1);
    index->costs = r.array<std::int32_t>(n);
    index->rowStarts = r.array<std::uint32_t>(n + 1);
    const auto left = r.array<std::uint16_t>(nRows);
    const auto right = r.array<std::uint16_t>(nRows);
    const auto cost = r.array<std::int16_t>(nRows);
    index->rows.resize(nRows);
    for (std::size_t i = 0; i < nRows; ++i)
    {
        index->rows[i] = {left[i], right[i], cost[i]};
    }
    index->rowLexemes = r.array<std::uint32_t>(nRows);
    const auto fields = r.array<std::uint32_t>(nLexemes * 5);
    index->lexemes.resize(nLexemes);
    for (std::size_t i = 0; i < nLexemes; ++i)
    {
        index->lexemes[i] = {fields[i * 5], fields[i * 5 + 1], fields[i * 5 + 2], fields[i * 5 + 3], fields[i * 5 + 4]};
    }
    index->stringStarts = r.array<std::uint32_t>(nStrings + 1);
    index->strings = r.text(nStringBytes);
    if (!r.atEnd() || index->starts.back() != nChars || index->rowStarts.back() != nRows ||
        index->stringStarts.back() != nStringBytes)
    {
        throw std::runtime_error("unidic.surfaces: the counts do not add up");
    }
    for (const std::uint32_t lex : index->rowLexemes)
    {
        if (lex >= nLexemes)
        {
            throw std::runtime_error("unidic.surfaces: a row names no word");
        }
    }
    return index;
}

/// The byte length of the first @p codepoints codepoints of @p text, or 0
/// when it has fewer.
std::size_t utf8PrefixBytes(std::string_view text, std::size_t codepoints)
{
    std::size_t at = 0;
    for (std::size_t n = 0; n < codepoints; ++n)
    {
        if (at >= text.size())
        {
            return 0;
        }
        const auto lead = static_cast<uint8_t>(text[at]);
        at += lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
    }
    return at <= text.size() ? at : 0;
}
} // namespace

std::string UniDicSearch::deriveSurfaceTable(SQLite::Database &db)
{
    const auto index = buildSurfaceCosts(db);
    return index ? surfaceCostsBlob(*index) : std::string();
}

std::shared_ptr<const UniDicSearch::SurfaceCosts> UniDicSearch::surfaceIndex()
{
    if (index_)
    {
        return index_;
    }
    std::lock_guard<std::mutex> lock(g_surfaceCostsMutex);
    const std::string file = base_->getDatabase()->getFilename();
    auto &slot = g_surfaceCosts[file];
    if (!slot && !g_surfaceCostsRefused.contains(file))
    {
        // Read from the corpus's engine tables, never built here (spec 038):
        // a corpus without them is refused where it is opened, and the
        // analyser answers nothing rather than a guess.
        const auto t0 = std::chrono::steady_clock::now();
        try
        {
            const auto blob = DictManagement::EngineTables::read(*base_->getDatabase(),
                                                                 DictManagement::EngineTables::kUniDicSurfaces);
            if (!blob)
            {
                LOG_ERROR("UniDic surface costs: the corpus has no engine tables; the analyser cannot run\n");
            }
            else if (blob->empty())
            {
                // Derived when UniDic held no rows: there is no index to have.
                LOG_INFO("UniDic surface costs: UniDic was empty when the engine tables were derived\n");
            }
            else
            {
                slot = surfaceCostsFromBlob(*blob);
                LOG_INFO("UniDic surface costs: {} surfaces, {} context rows, {} words, {} KB, read in {} ms\n",
                         slot->size(), slot->rows.size(), slot->lexemes.size(), blob->size() / 1024,
                         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
                             .count());
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("UniDic surface costs: the engine table is unreadable: {}\n", e.what());
        }
        if (!slot)
        {
            g_surfaceCostsRefused.insert(file);
        }
    }
    index_ = slot;
    return slot;
}

/// Calls @p onMatch(length in codepoints, entry index) for each surface of
/// @p index that is a codepoint prefix of @p text, shortest first. Longer
/// prefixes sort after shorter ones, so each search starts where the last
/// ended; and when nothing starts with a prefix, nothing starts with a
/// longer one.
template <typename OnMatch>
static void forEachPrefix(const UniDicSearch::SurfaceCosts &index, std::string_view text, OnMatch onMatch)
{
    constexpr std::size_t kMaxMorphemeLen = 20; // as common_prefix_morphemes
    std::size_t from = 0;
    for (std::size_t length = 1; length <= kMaxMorphemeLen; ++length)
    {
        const std::size_t bytes = utf8PrefixBytes(text, length);
        if (bytes == 0)
        {
            break;
        }
        const std::string_view prefix = text.substr(0, bytes);
        std::size_t lo = from;
        std::size_t hi = index.size();
        while (lo < hi)
        {
            const std::size_t mid = lo + (hi - lo) / 2;
            if (index.at(mid) < prefix)
            {
                lo = mid + 1;
            }
            else
            {
                hi = mid;
            }
        }
        if (lo == index.size() || index.at(lo).substr(0, prefix.size()) != prefix)
        {
            break;
        }
        if (index.at(lo) == prefix)
        {
            onMatch(length, lo);
        }
        from = lo;
    }
}

std::vector<UniDicPrefixRow> UniDicSearch::common_prefix_rows(const std::string &text)
{
    std::vector<UniDicPrefixRow> result;
    append_prefix_rows(text, result);
    return result;
}

void UniDicSearch::append_prefix_rows(std::string_view text, std::vector<UniDicPrefixRow> &out)
{
    RECORD_CALL();
    if (!available() || text.empty())
    {
        return;
    }
    const std::shared_ptr<const SurfaceCosts> index = surfaceIndex();
    if (!index)
    {
        return;
    }
    forEachPrefix(*index, text,
                  [&](std::size_t length, std::size_t entry)
                  {
                      for (std::uint32_t r = index->rowStarts[entry]; r < index->rowStarts[entry + 1]; ++r)
                      {
                          const SurfaceCosts::Row &row = index->rows[r];
                          out.push_back({length, row.left, row.right, row.cost});
                      }
                  });
}

std::vector<std::pair<std::size_t, std::int32_t>> UniDicSearch::common_prefix_costs(const std::string &text)
{
    RECORD_CALL();
    std::vector<std::pair<std::size_t, std::int32_t>> result;
    if (!available() || text.empty())
    {
        return result;
    }

    // No SQL in its place when the corpus has no engine tables (spec 038):
    // such a corpus is refused where it is opened, and answers nothing here.
    const std::shared_ptr<const SurfaceCosts> index = surfaceIndex();
    if (!index)
    {
        return result;
    }

    forEachPrefix(*index, text,
                  [&](std::size_t length, std::size_t entry) { result.emplace_back(length, index->costs[entry]); });
    return result;
}

std::optional<UniDicMorpheme> UniDicSearch::min_cost_morpheme(const std::string &surface)
{
    RECORD_CALL();
    if (!available() || surface.empty())
    {
        return std::nullopt;
    }
    try
    {
        // common_prefix_morphemes' query with one surface, so the row is the
        // one it would have chosen.
        static constexpr const char SQL[] =
            "SELECT surface, lemma, lemma_reading, POS1, conjugation_type, conjugation_form, "
            "MIN(CAST(cost AS INTEGER)) AS mcost FROM UniDic WHERE surface IN (?) GROUP BY surface;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, surface);
        if (!stmt.executeStep())
        {
            return std::nullopt;
        }
        UniDicMorpheme m;
        m.surface = stmt.getColumn("surface").getString();
        m.lemma = stmt.getColumn("lemma").getString();
        m.lemma_reading = stmt.getColumn("lemma_reading").getString();
        m.pos1 = stmt.getColumn("POS1").getString();
        m.conjugation_type = stmt.getColumn("conjugation_type").getString();
        m.conjugation_form = stmt.getColumn("conjugation_form").getString();
        m.cost = stmt.getColumn("mcost").getInt();
        return m;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("UniDicSearch::min_cost_morpheme", e);
        return std::nullopt;
    }
}

namespace
{
/// The joining tables by corpus file, like the surface index; never freed
/// while a reader may hold them (retired on invalidation, not destroyed).
std::mutex g_joinsMutex;
std::map<std::string, std::shared_ptr<const DictManagement::WordJoins::Tables>> g_joins;
std::vector<std::shared_ptr<const DictManagement::WordJoins::Tables>> g_retiredJoins;
} // namespace

bool UniDicSearch::has_joins()
{
    RECORD_CALL();
    if (joinsKnown_.load(std::memory_order_acquire))
    {
        return joins_.load(std::memory_order_acquire) != nullptr;
    }
    if (!available())
    {
        return false;
    }
    std::lock_guard<std::mutex> lock(g_joinsMutex);
    const std::string file = base_->getDatabase()->getFilename();
    auto &slot = g_joins[file];
    if (!slot)
    {
        auto tables = std::make_shared<DictManagement::WordJoins::Tables>();
        std::string why;
        if (DictManagement::WordJoins::read(*base_->getDatabase(), *tables, why))
        {
            LOG_INFO("UniDic joins: {} x {} groups, exact among {} x {} contexts, {} KB\n", tables->rightGroups,
                     tables->leftGroups, tables->keptRight.size(), tables->keptLeft.size(), tables->bytes() / 1024);
        }
        else
        {
            LOG_INFO("UniDic joins: none ({}); the analyser weighs word costs alone\n", why);
        }
        slot = std::move(tables);
    }
    joins_.store(slot->empty() ? nullptr : slot.get(), std::memory_order_release);
    joinsKnown_.store(true, std::memory_order_release);
    return joins_.load(std::memory_order_acquire) != nullptr;
}

namespace
{
/// The unknown words' rows by corpus file, read once (spec 034).
std::mutex g_unknownMutex;
std::map<std::string, std::shared_ptr<const std::vector<DictManagement::UnknownWords::Row>>> g_unknown;
} // namespace

std::shared_ptr<const std::vector<DictManagement::UnknownWords::Row>> UniDicSearch::unknown_rows()
{
    RECORD_CALL();
    static const auto none = std::make_shared<const std::vector<DictManagement::UnknownWords::Row>>();
    if (!available())
    {
        return none;
    }
    std::lock_guard<std::mutex> lock(g_unknownMutex);
    auto &slot = g_unknown[base_->getDatabase()->getFilename()];
    if (!slot)
    {
        auto rows = std::make_shared<const std::vector<DictManagement::UnknownWords::Row>>(
            DictManagement::UnknownWords::read(*base_->getDatabase()));
        LOG_INFO("UniDic unknown words: {} rows{}\n", rows->size(),
                 rows->empty() ? "; unknown text goes a character at a time" : "");
        slot = std::move(rows);
    }
    return slot;
}

std::int32_t UniDicSearch::join_cost(std::int32_t right, std::int32_t left) const
{
    const DictManagement::WordJoins::Tables *tables = joins_.load(std::memory_order_acquire);
    return tables ? tables->cost(right, left) : 0;
}

std::optional<UniDicMorpheme> UniDicSearch::morpheme_by_contexts(const std::string &surface, std::int32_t left_id,
                                                                 std::int32_t right_id)
{
    RECORD_CALL();
    if (!available() || surface.empty())
    {
        return std::nullopt;
    }
    // From the engine table, which keeps for each of a surface's contexts
    // the word of its cheapest row, the lowest ID among equals - the row
    // `ORDER BY cost, ID LIMIT 1` chose by a query a kept morpheme, 16 us
    // each (spec 038, research R4).
    const std::shared_ptr<const SurfaceCosts> index = surfaceIndex();
    if (!index)
    {
        return std::nullopt;
    }
    const auto entry = index->find(surface);
    if (!entry)
    {
        return std::nullopt;
    }
    for (std::uint32_t r = index->rowStarts[*entry]; r < index->rowStarts[*entry + 1]; ++r)
    {
        const SurfaceCosts::Row &row = index->rows[r];
        if (row.left != left_id || row.right != right_id)
        {
            continue;
        }
        const SurfaceCosts::Lexeme &word = index->lexemes[index->rowLexemes[r]];
        UniDicMorpheme m;
        m.surface = surface;
        m.lemma = index->text(word.lemma);
        m.lemma_reading = index->text(word.reading);
        m.pos1 = index->text(word.pos1);
        m.conjugation_type = index->text(word.conjugationType);
        m.conjugation_form = index->text(word.conjugationForm);
        m.cost = row.cost;
        m.left_id = row.left;
        m.right_id = row.right;
        return m;
    }
    return std::nullopt;
}

void UniDicSearch::invalidateAvailability()
{
    availability_ = Availability::Unknown;
    index_.reset();
    // The corpus changed under us: its index is rebuilt when next asked.
    {
        std::lock_guard<std::mutex> lock(g_surfaceCostsMutex);
        g_surfaceCosts.erase(base_->getDatabase()->getFilename());
    }
    {
        // Its unknown words' rows too; a holder keeps the old ones alive.
        std::lock_guard<std::mutex> unknownLock(g_unknownMutex);
        g_unknown.erase(base_->getDatabase()->getFilename());
    }
    // And its joining tables are read again; the old ones are retired, not
    // freed, since a lattice on another thread may be reading them.
    std::lock_guard<std::mutex> lock(g_joinsMutex);
    joins_.store(nullptr, std::memory_order_release);
    joinsKnown_.store(false, std::memory_order_release);
    if (auto it = g_joins.find(base_->getDatabase()->getFilename()); it != g_joins.end())
    {
        g_retiredJoins.push_back(std::move(it->second));
        g_joins.erase(it);
    }
}

} // namespace Search
