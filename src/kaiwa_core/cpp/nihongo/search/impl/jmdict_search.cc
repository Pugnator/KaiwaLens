#include "nihongo/jmdict_search.hpp"
#include "nihongo/nihongo.hpp"
#include "nihongo/unicode_convert.hpp"
#include "search_request.hpp"
#include "kana_proc.hpp"
#include "utils.hpp"
#include <format>
#include "logger/log.hpp"
#include <regex>
#include <iostream>
#include <set>
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hpp"
// The reference-cell parser is shared with the Antonym round on purpose: one
// grammar for `word` / `word・N` cells, one place for it to be right.
#include "nihongo/kotoba_antonym.hpp"
#include <algorithm>

namespace JMdictSearchStrategies
{
std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    try
    {
        SQLite::Statement entryIDs(*db->getDatabase(),
                                   "SELECT entry_id FROM ReadElement WHERE reb LIKE ? ORDER BY reb ASC;");

        LOG_DEBUG("Is there a reading? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
        SQLite::Statement entryIDs(*db->getDatabase(),
                                   "SELECT entry_id FROM KanjiElement WHERE keb LIKE ? ORDER BY keb ASC;");

        LOG_DEBUG("Is there a writing? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
        SQLite::Statement entryIDs(*db->getDatabase(), "SELECT entry_id FROM GLOSS WHERE gloss LIKE ? AND g_lang=?");

        LOG_DEBUG("Is there a glossary? '{}'\n", request.getStringToSearch());
        entryIDs.bind(1, request.getStringToSearch());
        entryIDs.bind(2, request.getLanguage());
        LOG_DEBUG("SQL: {}\n", entryIDs.getExpandedSQL());
        while (entryIDs.executeStep())
        {
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
            for (const auto &ref : Kotoba::Antonym::parseReferenceCell(cell))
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
        SQLite::Statement q(*base_->getDatabase(),
                            "SELECT ant FROM SenseElement WHERE entry_id=? AND ant IS NOT NULL AND ant<>'';");
        q.bind(1, id);
        while (q.executeStep())
        {
            for (const auto &ref : Kotoba::Antonym::parseReferenceCell(q.getColumn("ant").getString()))
            {
                result.push_back(AntonymRef{ref.word, ref.sense});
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

Nihongo::WordKinds JmdictSearch::kinds_by_id(uint32_t id)
{
    RECORD_CALL();
    if (id == 0)
    {
        return {};
    }
    return Nihongo::kindsFromPos(pos_by_id(id));
}

namespace
{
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
            tier = (std::max)(tier, 100u);
        }
        else if (tag == "ichi2" || tag == "news2" || tag == "spec2" || tag == "gai2")
        {
            tier = (std::max)(tier, 50u);
        }
        else if (tag.size() > 2 && tag.compare(0, 2, "nf") == 0)
        {
            const int bucket = std::atoi(tag.c_str() + 2);
            if (bucket >= 1 && bucket <= 48)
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
        static constexpr const char SQL[] =
            "SELECT DISTINCT gloss FROM GLOSS WHERE entry_id=? AND g_lang=? ORDER BY gloss ASC;";
        auto &stmt = stmtCache_.get(*base_->getDatabase(), SQL);
        stmt.bind(1, id);
        stmt.bind(2, lang);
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
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
        static constexpr const char SQL[] = "SELECT entry_id FROM KanjiElement WHERE keb=?;";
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
        static constexpr const char SQL[] = "SELECT entry_id FROM ReadElement WHERE reb=?;";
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
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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
            uint32_t posid = std::stoi(entryIDs.getColumn("entry_id"));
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