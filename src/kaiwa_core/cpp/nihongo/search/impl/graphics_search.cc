#include <algorithm>
#include <format>
#include <set>

#include "nihongo/unicode_convert.hpp"

#include "nihongo/graphics_search.hpp"
#include "logger/log.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hpp"

namespace GraphicsSearchStrategies
{
std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    return result;
}

std::vector<uint32_t> KanjiStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    return result;
}

std::vector<uint32_t> GlossaryStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    return result;
}

std::vector<uint32_t> CompositeStrategy::search(const Search::SearchRequest &request)
{
    RECORD_CALL();
    LOG_DEBUG("KanjiVG SearchRequest: {}\n", request.getStringToSearch());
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
} // namespace GraphicsSearchStrategies

namespace Search
{
std::string GraphicsSearch::svg_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    LOG_DEBUG("Searchig for SVG image for codepoint {:05x}\n", cp);
    try
    {
        if (SQLite::Statement query(*base_->getDatabase(),
                                    std::format("SELECT SVG FROM KanjiVG WHERE KVG='{:05x}';", cp));
            query.executeStep())
        {
            return query.getColumn("SVG").getString();
        }
        return std::string();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::string();
    }
}

Search::KanjiStrokePaths GraphicsSearch::stroke_paths_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    Search::KanjiStrokePaths result;
    try
    {
        // strokeID is "<kvg>-s<N>". N is decimal without padding, so string
        // order would put s10 before s2 — and stroke ORDER is the payload
        // here, not an implementation detail. Sort on the numeric suffix.
        SQLite::Statement query(*base_->getDatabase(),
                                std::format("SELECT d, type FROM KanjiVG_stroke WHERE strokeID LIKE '{:05x}-s%' "
                                            "ORDER BY CAST(substr(strokeID, 8) AS INTEGER);",
                                            cp));
        while (query.executeStep())
        {
            result.d.push_back(query.getColumn(0).getString());
            result.type.push_back(query.getColumn(1).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
    }
    return result;
}

std::vector<std::string> GraphicsSearch::components_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    std::vector<std::string> parts;
    try
    {
        SQLite::Statement query(*base_->getDatabase(),
                                std::format("SELECT element FROM KanjiVG_group WHERE groupID='{:05x}' "
                                            "AND element != '';",
                                            cp));
        while (query.executeStep())
        {
            parts.push_back(query.getColumn(0).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }

    // Drop ONE instance of the kanji itself — the whole, not a part. Leaving
    // it in dilutes every similarity score by a constant (#176).
    const std::string self = UnicodeConvert::toUTF8(std::u32string(1, static_cast<char32_t>(cp)));
    if (const auto it = std::find(parts.begin(), parts.end(), self); it != parts.end())
    {
        parts.erase(it);
    }
    return parts;
}

std::vector<Search::KanjiPlacedComponent> GraphicsSearch::placed_components_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    std::vector<Search::KanjiPlacedComponent> parts;
    try
    {
        // DISTINCT is load-bearing: KanjiVG splits enclosure strokes into
        // path fragments (国's 囗 appears twice as kamae, part 1 and part 2).
        // Unfolded, that produced a Forge round asking for 囗+囗 while the
        // actual content (玉, positionless inside the enclosure) was never
        // offered at all — the "kamae + kamae" bug report. Collapsed, such
        // kanji fall below the two-part gate and are excluded as targets,
        // which is the honest outcome: the flat table cannot express what
        // sits inside an enclosure.
        SQLite::Statement query(*base_->getDatabase(),
                                std::format("SELECT DISTINCT element, position FROM KanjiVG_group "
                                            "WHERE groupID='{:05x}' AND element != '' AND position != '';",
                                            cp));
        while (query.executeStep())
        {
            parts.push_back(
                Search::KanjiPlacedComponent{query.getColumn(0).getString(), query.getColumn(1).getString()});
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    return parts;
}

std::vector<std::string> GraphicsSearch::radicals_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    LOG_DEBUG("Searchig for radicals for codepoint {:x}", cp);
    try
    {
        SQLite::Statement query(*base_->getDatabase(), std::format("SELECT SVG FROM KanjiVG WHERE KVG='{:05x}';", cp));
        while (query.executeStep())
        {
            // Radical SVG results collected when returned by KanjiVG query
        }
        return std::vector<std::string>();
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return std::vector<std::string>();
    }
}

std::vector<uint32_t> GraphicsSearch::search(SearchRequest::Ptr request) const
{
    RECORD_CALL();
    std::vector<std::shared_ptr<SearchStrategy>> strategies;

    if (request->shouldSearchInReading())
    {
        strategies.push_back(std::make_shared<GraphicsSearchStrategies::ReadingStrategy>(base_));
    }
    if (request->shouldSearchInKanji())
    {
        strategies.push_back(std::make_shared<GraphicsSearchStrategies::KanjiStrategy>(base_));
    }
    if (request->shouldSearchInGlossary())
    {
        strategies.push_back(std::make_shared<GraphicsSearchStrategies::GlossaryStrategy>(base_));
    }

    auto strategy = std::make_shared<GraphicsSearchStrategies::CompositeStrategy>(strategies.begin(), strategies.end());
    return strategy->search(*request);
}
} // namespace Search