#include "dicts/engine_tables.hh"
#include "jmdict_surfaces.hh"
#include <cstdint>
#include <chrono>
#include <map>
#include <mutex>
#include "nihongo/jmdict_search.hh"
#include "nihongo/nihongo.hh"
#include "nihongo/unicode_convert.hh"
#include "search_request.hh"
#include "kana_proc.hh"
#include "utils.hh"
#include <format>
#include "logger/log.hpp"
#include <regex>
#include <iostream>
#include <unordered_set>
#include <set>
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hh"
// The reference-cell parser is shared with the Antonym round on purpose: one
// grammar for `word` / `word・N` cells, one place for it to be right.
#include "nihongo/antonym_ref.hh"
#include "nihongo/sense_tags.hh"
#include <algorithm>
#include <charconv>

namespace JMdictSearchStrategies
{
namespace
{
/// Whether the query carries a wildcard, after SearchRequest has turned a
/// typed `*` into `%` and `?` into `_`.
///
/// This decides the OPERATOR. `=` reaches an index and LIKE cannot, but LIKE
/// is the only one that can answer a wildcard - and wildcards are a feature
/// here, not an accident, so the choice has to be per query rather than once
/// in the source.
bool hasWildcard(std::string_view needle)
{
    return needle.find('%') != std::string_view::npos || needle.find('_') != std::string_view::npos;
}
} // namespace
std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        // Equality unless the query asks for a wildcard: LIKE cannot use
        // idx_readelement_reb, so a plain word scanned all 265,227 rows to
        // express an equality. Kana carry no case, so nothing else changes.
        static constexpr const char SQL_EQ[] = "SELECT entry_id FROM ReadElement WHERE reb = ? ORDER BY reb ASC;";
        static constexpr const char SQL_LIKE[] = "SELECT entry_id FROM ReadElement WHERE reb LIKE ? ORDER BY reb ASC;";
        SQLite::Statement entryIDs(*db->getDatabase(), hasWildcard(request.getStringToSearch()) ? SQL_LIKE : SQL_EQ);

        LOG_DEBUG("Is there a reading? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> KanjiStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("KanjiStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        // Same as the reading strategy: equality makes idx_kanjielement_keb
        // reachable, a wildcard keeps LIKE. Kanji carry no case either.
        static constexpr const char SQL_EQ[] = "SELECT entry_id FROM KanjiElement WHERE keb = ? ORDER BY keb ASC;";
        static constexpr const char SQL_LIKE[] = "SELECT entry_id FROM KanjiElement WHERE keb LIKE ? ORDER BY keb ASC;";
        SQLite::Statement entryIDs(*db->getDatabase(), hasWildcard(request.getStringToSearch()) ? SQL_LIKE : SQL_EQ);

        LOG_DEBUG("Is there a writing? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> GlossaryStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("GlossaryStrategy: {}\n", request.getStringToSearch());
    std::vector<uint32_t> result;
    try
    {
        // Equality, and therefore CASE-SENSITIVE - deliberately (request,
        // 2026-09-13). LIKE is case-insensitive for ASCII, so "polish" also
        // matched "Polish", "march" matched "March", "may" matched "May".
        // Those are different entries, and the `names` sense group exists
        // because proper nouns are worth keeping apart.
        //
        // The cost is that a query typed "Cat" no longer finds "cat". If
        // that matters more than the distinction, this wants COLLATE NOCASE
        // here and an index declared the same way - a BINARY index cannot
        // serve a NOCASE comparison.
        //
        // A wildcard query still goes through LIKE and so is still
        // case-INsensitive. That inconsistency is deliberate: making the
        // wildcard path case-sensitive means GLOB, which brings a different
        // pattern syntax to a `*` the user already typed.
        static constexpr const char SQL_EQ[] = "SELECT entry_id FROM GLOSS WHERE gloss = ? AND g_lang=?";
        // The public composite already sorts unique entry IDs. Define that
        // order here too, retaining raw duplicate IDs before composition.
        static constexpr const char SQL_LIKE[] =
            "SELECT entry_id FROM GLOSS WHERE gloss LIKE ? AND g_lang=? ORDER BY entry_id;";
        static constexpr const char SQL_PREFIX[] = "SELECT entry_id FROM GLOSS INDEXED BY idx_gloss_lang_gloss_like "
                                                   "WHERE gloss LIKE ? AND g_lang=? ORDER BY entry_id;";
        static constexpr const char SQL_SCAN[] = "SELECT entry_id FROM GLOSS INDEXED BY idx_gloss_lang_gloss "
                                                 "WHERE gloss LIKE ? AND g_lang=? ORDER BY entry_id;";
        const auto pattern = request.getStringToSearch();
        const bool wildcard = hasWildcard(pattern);
        bool prefix = false;
        if (wildcard && !pattern.empty() && pattern.front() != '%' && pattern.front() != '_')
        {
            prefix = db->getDatabase()
                         ->execAndGet(
                             "SELECT EXISTS(SELECT 1 FROM pragma_index_list('GLOSS') WHERE "
                             "name='idx_gloss_lang_gloss_like' AND partial=0) "
                             "AND (SELECT COUNT(*) FROM pragma_index_xinfo('idx_gloss_lang_gloss_like') WHERE key=1)=2 "
                             "AND EXISTS(SELECT 1 FROM pragma_index_xinfo('idx_gloss_lang_gloss_like') WHERE seqno=0 "
                             "AND name='g_lang') "
                             "AND EXISTS(SELECT 1 FROM pragma_index_xinfo('idx_gloss_lang_gloss_like') WHERE seqno=1 "
                             "AND name='gloss' AND coll='NOCASE');")
                         .getInt() != 0;
        }
        const bool binaryIndex = wildcard && !prefix &&
                                 db->getDatabase()
                                         ->execAndGet("SELECT EXISTS(SELECT 1 FROM sqlite_master WHERE type='index' "
                                                      "AND tbl_name='GLOSS' AND name='idx_gloss_lang_gloss');")
                                         .getInt() != 0;
        SQLite::Statement entryIDs(*db->getDatabase(),
                                   wildcard ? (prefix ? SQL_PREFIX : (binaryIndex ? SQL_SCAN : SQL_LIKE)) : SQL_EQ);

        LOG_DEBUG("Is there a glossary? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        entryIDs.bind(2, request.getLanguage());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> CompositeStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("JM dict SearchRequest: {}\n", request.getStringToSearch());
    std::set<uint32_t> uniqueResults;
    for (const auto &strategy : strategies)
    {
        LOG_DEBUG("Strategy: {}\n", strategy->name());
        auto ids = strategy->search(request);
        uniqueResults.insert(ids.begin(), ids.end());
    }
    LOG_DEBUG("Unique results: {}\n", uniqueResults.size());
    return std::vector<uint32_t>(uniqueResults.begin(), uniqueResults.end());
}
} // namespace JMdictSearchStrategies

namespace Search
{
std::vector<uint32_t> JmdictSearch::search(SearchRequest::Ptr request)
{
    RECORD_CALL();
    std::vector<std::shared_ptr<SearchStrategy>> strategies;

    if (request->shouldSearchInReading())
    {
        strategies.push_back(std::make_shared<JMdictSearchStrategies::ReadingStrategy>(base_));
    }
    if (request->shouldSearchInKanji())
    {
        strategies.push_back(std::make_shared<JMdictSearchStrategies::KanjiStrategy>(base_));
    }
    if (request->shouldSearchInGlossary())
    {
        strategies.push_back(std::make_shared<JMdictSearchStrategies::GlossaryStrategy>(base_));
    }

    auto strategy = std::make_shared<JMdictSearchStrategies::CompositeStrategy>(strategies.begin(), strategies.end());
    return strategy->search(*request);
}

std::vector<uint32_t> JmdictSearch::cross_refs_by_id(uint32_t origId) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;

    // The cell is TEXT: `word` or `word・N`, several joined by '\n'. The old
    // body called getColumn("xref").getInt() on it - 0 of the 34,808 stored
    // values are integer-castable, so this function returned nothing for its
    // whole life (spec 021, research R3). Parse, then resolve each word.
    try
    {
        SQLite::Statement xrefList(*base_->getDatabase(),
                                   "SELECT xref FROM SenseElement WHERE entry_id=? AND xref IS NOT NULL AND xref<>'';");
        xrefList.bind(1, origId);

        while (xrefList.executeStep())
        {
            const std::string cell = xrefList.getColumn("xref").getString();
            for (const auto &ref : Nihongo::Antonym::parseReferenceCell(cell))
            {
                // const_cast: id_by_kanji/id_by_reading are cached lookups
                // that were never marked const; this method's constness
                // predates them and is worth keeping for its callers.
                auto *self = const_cast<JmdictSearch *>(this);
                auto ids = self->id_by_kanji(ref.word);
                if (ids.empty())
                {
                    ids = self->id_by_reading(ref.word);
                }
                for (const auto id : ids)
                {
                    if (id != origId && std::find(result.begin(), result.end(), id) == result.end())
                    {
                        result.emplace_back(id);
                    }
                }
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }

    return result;
}

std::vector<uint32_t> JmdictSearch::homophones_by_reading(const std::string &reb)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        // Kanji-form entries only (research R1): without that requirement
        // every reading is a "group" of itself plus kana-only particles.
        static constexpr const char SQL[] = "SELECT DISTINCT r.entry_id FROM ReadElement r "
                                            "JOIN KanjiElement k ON k.entry_id = r.entry_id WHERE r.reb = ?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, reb);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("entry_id").getInt());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<AntonymRef> JmdictSearch::antonyms_by_id(uint32_t id) const
{
    RECORD_CALL();
    std::vector<AntonymRef> result;
    try
    {
        // COALESCE so an older corpus, which has no sense_no, yields 0 and
        // the caller falls back to the behaviour it had before.
        const bool hasSenses = const_cast<JmdictSearch *>(this)->corpusHasSenseNumbers();
        SQLite::Statement q(*base_->getDatabase(),
                            hasSenses ? "SELECT ant, COALESCE(sense_no, 0) AS sense_no FROM SenseElement "
                                        "WHERE entry_id=? AND ant IS NOT NULL AND ant<>'';"
                                      : "SELECT ant, 0 AS sense_no FROM SenseElement "
                                        "WHERE entry_id=? AND ant IS NOT NULL AND ant<>'';");
        q.bind(1, id);
        while (q.executeStep())
        {
            const int32_t sourceSense = q.getColumn("sense_no").getInt();
            for (const auto &ref : Nihongo::Antonym::parseReferenceCell(q.getColumn("ant").getString()))
            {
                result.push_back(AntonymRef{ref.word, ref.sense, sourceSense});
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

namespace
{
/// The score of the first tier: priorityCellScore gives at least this to a
/// form with a tier-1 tag, and less to any other.
constexpr uint32_t kTierOne = 100;

/// Score one ke_pri/re_pri cell (newline-separated tags, e.g.
/// "ichi1\nnews1\nnf04"). Tier-1 tags (ichi1/news1/spec1/gai1) mark the
/// core common vocabulary; tier-2 the next band; nfXX is the wordfreq
/// bucket, 01 most frequent. The result is a coarse frequency ordinal —
/// enough to put 時 above 斎, which is all ranking needs.
uint32_t priorityCellScore(const std::string &cell)
{
    uint32_t tier = 0;
    uint32_t nfBonus = 0;
    std::size_t pos = 0;
    while (pos < cell.size())
    {
        std::size_t end = cell.find('\n', pos);
        if (end == std::string::npos)
        {
            end = cell.size();
        }
        const std::string tag = cell.substr(pos, end - pos);
        if (tag == "ichi1" || tag == "news1" || tag == "spec1" || tag == "gai1")
        {
            tier = (std::max)(tier, kTierOne);
        }
        else if (tag == "ichi2" || tag == "news2" || tag == "spec2" || tag == "gai2")
        {
            tier = (std::max)(tier, 50u);
        }
        else if (tag.size() > 2 && tag.compare(0, 2, "nf") == 0)
        {
            int32_t bucket = 0;
            const auto parsed = std::from_chars(tag.data() + 2, tag.data() + tag.size(), bucket);
            if (parsed.ec == std::errc{} && bucket >= 1 && bucket <= 48)
            {
                nfBonus = (std::max)(nfBonus, static_cast<uint32_t>(49 - bucket));
            }
        }
        pos = end + 1;
    }
    return tier + nfBonus;
}
} // namespace

uint32_t JmdictSearch::priority_score_by_id(uint32_t id, const std::string &writtenForm)
{
    RECORD_CALL();
    uint32_t entryBest = 0;
    uint32_t formBest = 0;
    try
    {
        static constexpr const char SQL_KE[] = "SELECT keb, ke_pri FROM KanjiElement WHERE entry_id=?;";
        auto &ke = stmtCache_.get(*base_->getDatabase(), SQL_KE);
        ke.bind(1, id);
        while (ke.executeStep())
        {
            const uint32_t score = priorityCellScore(ke.getColumn(1).getString());
            entryBest = (std::max)(entryBest, score);
            if (!writtenForm.empty() && ke.getColumn(0).getString() == writtenForm)
            {
                formBest = (std::max)(formBest, score);
            }
        }

        static constexpr const char SQL_RE[] = "SELECT reb, re_pri FROM ReadElement WHERE entry_id=?;";
        auto &re = stmtCache_.get(*base_->getDatabase(), SQL_RE);
        re.bind(1, id);
        while (re.executeStep())
        {
            const uint32_t score = priorityCellScore(re.getColumn(1).getString());
            entryBest = (std::max)(entryBest, score);
            if (!writtenForm.empty() && re.getColumn(0).getString() == writtenForm)
            {
                formBest = (std::max)(formBest, score);
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return 0;
    }
    // The form term is what "prioritize how it is actually written" means:
    // 時 hovered as とき scores its re_pri again, so an entry common AS
    // WRITTEN outranks one merely common in some other spelling.
    return entryBest + formBest;
}

bool JmdictSearch::common_by_id(uint32_t id)
{
    RECORD_CALL();
    // Without a written form the score is the entry's best form's alone.
    return priority_score_by_id(id, std::string()) >= kTierOne;
}

bool JmdictSearch::corpusHasSenseNumbers()
{
    // Probed once. A corpus compiled before sense_no exists cannot say
    // which sense anything belongs to, so every sense-aware feature has to
    // turn itself off rather than guess - and users keep a corpus for a
    // long time, so this is the normal case until they re-download.
    if (senseColumnsChecked_)
    {
        return senseColumnsPresent_;
    }
    senseColumnsChecked_ = true;
    senseColumnsPresent_ = false;
    try
    {
        SQLite::Statement q(*base_->getDatabase(), "SELECT (SELECT COUNT(*) FROM pragma_table_info(?) WHERE name=?) "
                                                   "+ (SELECT COUNT(*) FROM pragma_table_info(?) WHERE name=?);");
        q.bind(1, "GLOSS");
        q.bind(2, "sense_no");
        q.bind(3, "MISC");
        q.bind(4, "sense_no");
        senseColumnsPresent_ = q.executeStep() && q.getColumn(0).getInt() == 2;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    if (!senseColumnsPresent_)
    {
        LOG_INFO("JMdict: corpus has no sense numbers; sense filtering is off "
                 "until the dictionaries are rebuilt\n");
    }
    return senseColumnsPresent_;
}

std::unordered_set<int32_t> JmdictSearch::hiddenSenses(uint32_t id)
{
    std::unordered_set<int32_t> hidden;
    if (!corpusHasSenseNumbers())
    {
        return hidden;
    }
    const auto &mask = senseMask();
    if (mask.empty())
    {
        return hidden;
    }

    try
    {
        // MISC carries the register tags.
        static constexpr const char MISC_SQL[] =
            "SELECT misc, COALESCE(sense_no, 0) AS sense_no FROM MISC WHERE entry_id=?;";
        auto &miscStmt = stmtCache_.get(*base_->getDatabase(), MISC_SQL);
        miscStmt.bind(1, id);
        while (miscStmt.executeStep())
        {
            const int32_t senseNo = miscStmt.getColumn("sense_no").getInt();
            if (senseNo != 0 && mask.hidesMiscTag(miscStmt.getColumn("misc").getString()))
            {
                hidden.insert(senseNo);
            }
        }

        // Dialect is not a MISC tag - it has its own column on the sense.
        if (mask.has(Nihongo::SenseTags::Group::Dialect))
        {
            static constexpr const char DIAL_SQL[] = "SELECT COALESCE(sense_no, 0) AS sense_no FROM SenseElement "
                                                     "WHERE entry_id=? AND dial IS NOT NULL AND dial<>'';";
            auto &dialStmt = stmtCache_.get(*base_->getDatabase(), DIAL_SQL);
            dialStmt.bind(1, id);
            while (dialStmt.executeStep())
            {
                const int32_t senseNo = dialStmt.getColumn("sense_no").getInt();
                if (senseNo != 0)
                {
                    hidden.insert(senseNo);
                }
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return hidden;
}

const Nihongo::SenseTags::Mask &JmdictSearch::senseMask()
{
    // Read once per process. Changing the setting takes a restart, which
    // matches every other dictionary setting here.
    static const Nihongo::SenseTags::Mask kMask = Nihongo::SenseTags::configuredMask();
    return kMask;
}

bool JmdictSearch::allSensesHidden(uint32_t id)
{
    if (!corpusHasSenseNumbers())
    {
        return false;
    }
    const auto hidden = hiddenSenses(id);
    if (hidden.empty())
    {
        return false;
    }
    try
    {
        // Only senses that actually carry an English gloss count: a sense
        // with no gloss shows nothing either way, and counting it would
        // make words look salvageable when they are not.
        static constexpr const char SQL[] =
            "SELECT DISTINCT sense_no FROM GLOSS WHERE entry_id=? AND g_lang=? AND sense_no>0;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        stmt.bind(2, "eng");
        bool any = false;
        while (stmt.executeStep())
        {
            any = true;
            if (!hidden.contains(stmt.getColumn(0).getInt()))
            {
                return false; // at least one sense survives
            }
        }
        return any;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return false;
    }
}

std::vector<std::string> JmdictSearch::gloss_by_sense(uint32_t id, int32_t senseNo)
{
    // The glosses of ONE sense, in their own order. A sense can carry
    // several - 猫 sense 1 is "cat (esp. the domestic cat, Felis catus)"
    // AND "feline" - which is exactly why indexing gloss_by_id() by sense
    // number would have been wrong.
    std::vector<std::string> result;
    if (senseNo <= 0 || !corpusHasSenseNumbers())
    {
        return result;
    }
    try
    {
        static constexpr const char SQL[] = "SELECT gloss FROM GLOSS "
                                            "WHERE entry_id=? AND g_lang=? AND sense_no=? ORDER BY ID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        stmt.bind(2, "eng");
        stmt.bind(3, senseNo);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("gloss").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<std::string> JmdictSearch::gloss_by_id(uint32_t id)
{
    RECORD_CALL();
    if (auto hit = glossCache_.get(id))
    {
        return *hit;
    }
    std::vector<std::string> result;
    const std::string lang = "eng";
    try
    {
        // ORDER BY ID, not BY GLOSS. Rows are inserted in JMdict document
        // order, so ID is sense order; sorting alphabetically threw that away
        // and left "the first gloss" meaning "the one earliest in the
        // alphabet".
        //
        // Callers overwhelmingly take glosses.front() as THE meaning of a
        // word - the OCR popup, eight sites in the game, the Lua binding and
        // the webapp all do - so this decided which sense a learner was shown
        // for every word in the product. 猫 has seven glosses led by "cat
        // (esp. the domestic cat, Felis catus)"; alphabetically the first is
        // "bottom (submissive partner of a homosexual relationship)", and
        // that is what the Antonym round put on screen (field report,
        // 2026-09-10). 大きい read "big, decisive, extensive" instead of
        // "big, large, great".
        //
        // DISTINCT is gone with it: it cannot be combined with ORDER BY ID
        // when ID is not selected, and de-duplicating here keeps the first
        // occurrence rather than an arbitrary one - which is the whole point.
        // Senses the settings hide, resolved once per entry. Empty when
        // the corpus predates sense_no, in which case nothing can be
        // identified and nothing is hidden - the old behaviour exactly.
        const bool hasSenses = corpusHasSenseNumbers();
        const std::unordered_set<int32_t> hidden = hasSenses ? hiddenSenses(id) : std::unordered_set<int32_t>{};

        // Two statements, chosen by what the corpus actually has. Naming a
        // missing column is an error, not a null - the query fails whole,
        // and gloss_by_id returning {} takes every meaning in the product
        // with it.
        static constexpr const char SQL_WITH_SENSE[] = "SELECT gloss, COALESCE(sense_no, 0) AS sense_no FROM GLOSS "
                                                       "WHERE entry_id=? AND g_lang=? ORDER BY ID ASC;";
        static constexpr const char SQL_PLAIN[] =
            "SELECT gloss, 0 AS sense_no FROM GLOSS WHERE entry_id=? AND g_lang=? ORDER BY ID ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), hasSenses ? SQL_WITH_SENSE : SQL_PLAIN);
        stmt.bind(1, id);
        stmt.bind(2, lang);
        std::unordered_set<std::string> seen;
        std::vector<std::string> unfiltered;
        while (stmt.executeStep())
        {
            std::string gloss = stmt.getColumn("gloss").getString();
            const int32_t senseNo = stmt.getColumn("sense_no").getInt();
            if (!seen.insert(gloss).second)
            {
                continue;
            }
            unfiltered.push_back(gloss);
            if (senseNo != 0 && hidden.contains(senseNo))
            {
                continue;
            }
            result.emplace_back(std::move(gloss));
        }

        // Never leave a word with no meaning at all. A word whose every
        // sense is filtered still has to display something - an entry
        // showing nothing is worse than one showing a sense the reader
        // would have skipped (docs/SENSE-FILTERING.md).
        if (result.empty())
        {
            result = std::move(unfiltered);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    glossCache_.put(id, result);
    return result;
}

std::vector<std::string> JmdictSearch::kanji_by_id(uint32_t id)
{
    RECORD_CALL();
    if (auto hit = kanjiCache_.get(id))
    {
        return *hit;
    }
    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT keb FROM KanjiElement WHERE entry_id=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("keb").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    kanjiCache_.put(id, result);
    return result;
}

std::vector<std::string> JmdictSearch::read_by_id(uint32_t id)
{
    RECORD_CALL();
    if (auto hit = readCache_.get(id))
    {
        return *hit;
    }
    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT reb FROM ReadElement WHERE entry_id=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("reb").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    readCache_.put(id, result);
    return result;
}

std::vector<std::string> JmdictSearch::priority_tags(const std::string &word) const
{
    RECORD_CALL();
    std::vector<std::string> tags;
    try
    {
        SQLite::Statement stmt(*base_->getDatabase(), "SELECT ke_pri AS p FROM KanjiElement WHERE keb=? "
                                                      "UNION ALL SELECT re_pri AS p FROM ReadElement WHERE reb=?;");
        stmt.bind(1, word);
        stmt.bind(2, word);
        while (stmt.executeStep())
        {
            const auto col = stmt.getColumn(0);
            if (!col.isNull())
            {
                std::string p = col.getString();
                if (!p.empty())
                {
                    tags.push_back(std::move(p));
                }
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return tags;
}

std::vector<std::string> JmdictSearch::misc_by_id(uint32_t id) const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT misc FROM MISC WHERE entry_id=? ORDER BY misc ASC;");
        entryIDs.bind(1, id);
        while (entryIDs.executeStep())
        {
            std::string miscValue = entryIDs.getColumn("misc");
            result.emplace_back(miscValue);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<std::string> JmdictSearch::pos_by_id(uint32_t id)
{
    RECORD_CALL();
    if (auto hit = posCache_.get(id))
    {
        return *hit;
    }
    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT DISTINCT pos FROM POS WHERE entry_id=? ORDER BY pos ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("pos").getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    posCache_.put(id, result);
    return result;
}

std::vector<std::pair<std::string, std::string>> JmdictSearch::conjugated_forms_by_id(uint32_t id)
{
    RECORD_CALL();
    std::vector<std::pair<std::string, std::string>> result;
    try
    {
        static constexpr const char SQL[] = "SELECT method, form FROM ConjugatedForms WHERE entry_id=? ORDER BY ID;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn(0).getString(), stmt.getColumn(1).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        // No table: a corpus built before spec 032. Not handled - it is
        // rebuilt (contracts/corpus-changes.md) - but said once, not per word.
        static std::once_flag said;
        std::call_once(said, [&e] { LOG_INFO("ConjugatedForms: {}; the card shows no tables\n", e.what()); });
        return {};
    }
    return result;
}

std::vector<JmdictSense> JmdictSearch::senses_by_id(uint32_t id)
{
    RECORD_CALL();
    std::vector<JmdictSense> senses;
    try
    {
        const bool numbered = corpusHasSenseNumbers();
        // In row order, which is JMdict's: a sense opens where its first
        // gloss is. Without sense numbers, one sense holds them all, as
        // gloss_by_id gives them.
        SQLite::Statement glosses(*base_->getDatabase(),
                                  numbered
                                      ? "SELECT COALESCE(sense_no, 0), gloss FROM GLOSS "
                                        "WHERE entry_id=? AND g_lang='eng' ORDER BY ID;"
                                      : "SELECT 0, gloss FROM GLOSS WHERE entry_id=? AND g_lang='eng' ORDER BY ID;");
        glosses.bind(1, id);
        std::map<int32_t, std::size_t> at;
        std::set<std::pair<int32_t, std::string>> seen;
        while (glosses.executeStep())
        {
            const int32_t number = glosses.getColumn(0).getInt();
            std::string gloss = glosses.getColumn(1).getString();
            if (!seen.emplace(number, gloss).second)
            {
                continue;
            }
            const auto [slot, added] = at.try_emplace(number, senses.size());
            if (added)
            {
                senses.emplace_back();
            }
            senses[slot->second].glosses.push_back(std::move(gloss));
        }
        SQLite::Statement notes(*base_->getDatabase(),
                                numbered ? "SELECT COALESCE(sense_no, 0), s_inf FROM SenseElement "
                                           "WHERE entry_id=? AND s_inf IS NOT NULL AND s_inf<>'' ORDER BY ID;"
                                         : "SELECT 0, s_inf FROM SenseElement "
                                           "WHERE entry_id=? AND s_inf IS NOT NULL AND s_inf<>'' ORDER BY ID;");
        notes.bind(1, id);
        while (notes.executeStep())
        {
            // A note on a sense with no English gloss has no sense to go to.
            if (const auto slot = at.find(notes.getColumn(0).getInt()); slot != at.end())
            {
                senses[slot->second].info.push_back(notes.getColumn(1).getString());
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return senses;
}

std::vector<std::string> JmdictSearch::sense_info_by_id(uint32_t id) const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(),
                                   "SELECT s_inf FROM SenseElement WHERE entry_id=? ORDER BY s_inf ASC;");
        entryIDs.bind(1, id);
        while (entryIDs.executeStep())
        {
            std::string senseInfo = entryIDs.getColumn("s_inf");
            result.emplace_back(senseInfo);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<std::string> JmdictSearch::misc_list() const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement misclist(*base_->getDatabase(),
                                   "SELECT DISTINCT misc FROM MISC WHERE misc != \"\" ORDER BY misc ASC;");
        while (misclist.executeStep())
        {
            std::string misc = misclist.getColumn("misc");
            result.emplace_back(misc);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<std::string> JmdictSearch::pos_list() const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement poslist(*base_->getDatabase(),
                                  "SELECT DISTINCT pos FROM POS WHERE pos != \"\" ORDER BY pos ASC;");
        while (poslist.executeStep())
        {
            std::string pos = poslist.getColumn("pos");
            result.emplace_back(pos);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<std::string> JmdictSearch::fields_list() const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement fieldlist(*base_->getDatabase(),
                                    "SELECT DISTINCT field FROM SenseElement WHERE field != \"\" ORDER BY field ASC;");
        while (fieldlist.executeStep())
        {
            std::string field = fieldlist.getColumn("field");
            result.emplace_back(field);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<std::string> JmdictSearch::dialect_list() const
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        SQLite::Statement diallist(*base_->getDatabase(),
                                   "SELECT DISTINCT dial FROM SenseElement WHERE dial != \"\" ORDER BY dial ASC;");
        while (diallist.executeStep())
        {
            std::string dial = diallist.getColumn("dial");
            result.emplace_back(dial);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_field(const std::string &field) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM SenseElement WHERE field=?;");

        entryIDs.bind(1, field);

        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_pos(const std::string &field) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM POS WHERE pos=?;");
        entryIDs.bind(1, field);

        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_kanji(const std::string &word)
{
    RECORD_CALL();
    LOG_DEBUG("Kanji search: {}\n", word);
    if (auto hit = idByKanjiCache_.get(word))
    {
        return *hit;
    }
    std::vector<uint32_t> result;
    try
    {
        // Ordered, not just filtered. A surface can belong to several
        // entries and callers take the first; rowid order made that the
        // oldest entry rather than the likeliest word. Forms flagged with
        // a ke_inf ("rarely used kanji form", "irregular") go last, then
        // entries with no priority marker, then by id so the result stays
        // deterministic. 彼 -> かれ, not あれ.
        static constexpr const char SQL[] = "SELECT entry_id FROM KanjiElement WHERE keb=?"
                                            " ORDER BY (CASE WHEN COALESCE(ke_inf,'')='' THEN 0 ELSE 1 END),"
                                            " (CASE WHEN COALESCE(ke_pri,'')='' THEN 1 ELSE 0 END), entry_id;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("entry_id").getInt());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    idByKanjiCache_.put(word, result);
    return result;
}

namespace
{
/// The maps by corpus file, as UniDic's surface index is kept.
std::mutex g_surfaceMapsMutex;
std::map<std::string, std::shared_ptr<const JmdictSurfaces>> g_surfaceMaps;
std::set<std::string> g_surfaceMapsRefused;
} // namespace

std::shared_ptr<const JmdictSurfaces> JmdictSearch::surfaceMap()
{
    std::lock_guard<std::mutex> lock(g_surfaceMapsMutex);
    const std::string file = base_->getDatabase()->getFilename();
    auto &slot = g_surfaceMaps[file];
    if (!slot && !g_surfaceMapsRefused.contains(file))
    {
        const auto t0 = std::chrono::steady_clock::now();
        try
        {
            if (const auto blob = DictManagement::EngineTables::read(*base_->getDatabase(),
                                                                     DictManagement::EngineTables::kJmdictSurfaces);
                blob && !blob->empty())
            {
                slot = JmdictSurfaces::fromBlob(*blob);
                LOG_INFO("JMdict surfaces: {} surfaces, read in {} ms\n", slot->size(),
                         std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
                             .count());
            }
        }
        catch (const std::exception &e)
        {
            LOG_ERROR("JMdict surfaces: the engine table is unreadable: {}\n", e.what());
        }
        if (!slot)
        {
            g_surfaceMapsRefused.insert(file);
        }
    }
    return slot;
}

std::vector<std::string> JmdictSearch::all_surface_forms()
{
    RECORD_CALL();
    std::vector<std::string> result;
    try
    {
        static constexpr const char SQL[] = "SELECT DISTINCT keb FROM KanjiElement "
                                            "UNION "
                                            "SELECT DISTINCT reb FROM ReadElement;";
        // One-shot bulk query — a local statement, not the reusable cache.
        SQLite::Statement stmt(*base_->getDatabase(), SQL);
        while (stmt.executeStep())
        {
            std::string surface = stmt.getColumn(0).getString();
            if (!surface.empty())
            {
                result.push_back(std::move(surface));
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_reading(const std::string &word)
{
    RECORD_CALL();
    if (auto hit = idByReadingCache_.get(word))
    {
        return *hit;
    }
    std::vector<uint32_t> result;
    try
    {
        // Same ranking as id_by_kanji, on the reading side: re_inf marks a
        // reading as irregular or outdated, re_pri marks a common one.
        static constexpr const char SQL[] = "SELECT entry_id FROM ReadElement WHERE reb=?"
                                            " ORDER BY (CASE WHEN COALESCE(re_inf,'')='' THEN 0 ELSE 1 END),"
                                            " (CASE WHEN COALESCE(re_pri,'')='' THEN 1 ELSE 0 END), entry_id;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("entry_id").getInt());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    idByReadingCache_.put(word, result);
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_glossary(const std::string &word)
{
    RECORD_CALL();
    if (auto hit = idByGlossaryCache_.get(word))
    {
        return *hit;
    }
    std::vector<uint32_t> result;
    try
    {
        static constexpr const char SQL[] = "SELECT entry_id FROM GLOSS WHERE gloss=? AND g_lang=?;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, word);
        stmt.bind(2, "eng");
        while (stmt.executeStep())
        {
            result.emplace_back(stmt.getColumn("entry_id").getInt());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    idByGlossaryCache_.put(word, result);
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_misc(const std::string &misc) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM MISC WHERE misc=?;");
        entryIDs.bind(1, misc);

        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}

std::vector<uint32_t> JmdictSearch::id_by_dialect(const std::string &dial) const
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*base_->getDatabase(), "SELECT entry_id FROM SenseElement WHERE dial=?;");
        entryIDs.bind(1, dial);

        while (entryIDs.executeStep())
        {
            uint32_t posid = entryIDs.getColumn("entry_id").getUInt();
            result.emplace_back(posid);
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<uint32_t>();
    }
    return result;
}
} // namespace Search