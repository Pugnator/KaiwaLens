#include "nihongo/unidic_search.hh"
#include "nihongo/unicode_convert.hh"
#include "kana_proc.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include "logger/log.hpp"
#include "metrics/profiler.hh"

#include <string>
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
            stmt.bind(static_cast<int>(i + 1), prefixes[i]);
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

void UniDicSearch::invalidateAvailability()
{
    availability_ = Availability::Unknown;
}

} // namespace Search
