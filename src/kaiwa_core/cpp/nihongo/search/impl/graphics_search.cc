#include <cstdint>
#include <algorithm>
#include <charconv>
#include <format>
#include <map>
#include <set>

#include "nihongo/unicode_convert.hh"

#include "base64.hh"
#include "dicts/kanji_vg_stroke_groups.hh"
#include "nihongo/graphics_search.hh"
#include "logger/log.hpp"
#include <SQLiteCpp/SQLiteCpp.h>
#include "metrics/profiler.hh"

namespace GraphicsSearchStrategies
{
std::vector<uint32_t> ReadingStrategy::search(const Search::SearchRequest & /*request*/)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    return result;
}

std::vector<uint32_t> KanjiStrategy::search(const Search::SearchRequest & /*request*/)
{
    RECORD_CALL();
    std::vector<uint32_t> result;
    return result;
}

std::vector<uint32_t> GlossaryStrategy::search(const Search::SearchRequest & /*request*/)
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

namespace
{
/// KanjiVG keys a codepoint as five lowercase hex digits ("0732b"). Built
/// once per call and bound, rather than pasted into the SQL: a statement
/// whose text changes every call can never be cached.
std::string kvgKey(uint32_t cp)
{
    return std::format("{:05x}", cp);
}
} // namespace

namespace Search
{
std::string GraphicsSearch::svg_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    LOG_DEBUG("Searchig for SVG image for codepoint {:05x}\n", cp);
    try
    {
        static constexpr const char SQL[] = "SELECT SVG FROM KanjiVG WHERE KVG=?;";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp));
        if (query.executeStep())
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
        // A RANGE, not a prefix LIKE. SQLite cannot use an index for LIKE,
        // so the LIKE form scanned all 79,865 rows; the half-open range is
        // the same set of keys and uses idx_kanjivg_stroke_strokeId.
        static constexpr const char SQL[] = "SELECT d, type FROM KanjiVG_stroke "
                                            "WHERE strokeID >= ? AND strokeID < ? "
                                            "ORDER BY CAST(substr(strokeID, 8) AS INTEGER);";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp) + "-s");
        query.bind(2, kvgKey(cp) + "-t");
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
    // A corpus without the KanjiVG_stroke table (built before it), or
    // without this kanji in it: the SVG holds the same strokes. Without
    // this the word card drew no stroke order on such a corpus.
    if (result.d.empty())
    {
        if (const std::string svg = svg_by_cp(cp); !svg.empty())
        {
            for (auto &path : DictManagement::strokePathsFromKanjiVgSvg(base64_decode(svg)))
            {
                result.d.push_back(std::move(path.d));
                result.type.push_back(std::move(path.type));
            }
        }
    }
    return result;
}

std::vector<std::string> GraphicsSearch::components_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    std::vector<std::string> parts;
    try
    {
        static constexpr const char SQL[] = "SELECT element FROM KanjiVG_group WHERE groupID=? "
                                            "AND element != '';";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp));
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
    std::vector<Search::KanjiPlacedComponent> rows;
    try
    {
        // DISTINCT is load-bearing: KanjiVG splits enclosure strokes into
        // path fragments (国's 囗 appears twice as kamae, part 1 and part 2).
        // kvg:radical rides along: KanjiVG names the KIND of radical
        // ("general", "nelson", "tradit") on the component that IS one, so
        // its presence is the flag — free with the split, and the answer
        // key the Victory Seal needs. Measured on the shipped game corpus:
        // 5096 kanji carry exactly one flagged part, 93% of decomposable.
        static constexpr const char SQL[] = "SELECT DISTINCT element, position, radical FROM KanjiVG_group "
                                            "WHERE groupID=? AND element != '' AND position != '';";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp));
        while (query.executeStep())
        {
            Search::KanjiPlacedComponent component;
            component.element = query.getColumn(0).getString();
            component.position = query.getColumn(1).getString();
            component.radical = !query.getColumn(2).isNull() && !query.getColumn(2).getString().empty();
            rows.push_back(std::move(component));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }

    // The flat table keeps EVERY group of the kanji with no parent links,
    // so the rows are the whole tree flattened: for 買 that is 罒+貝 and
    // then 貝's own 目+八 again — a four-part "top + bottom + top + bottom"
    // answer no player could defend (the corpus stores no SVG text to walk,
    // only these tables). Recover the immediate split by subtraction: each
    // listed part that is itself decomposed accounts for its internals, so
    // one instance of every element inside a listed part is removed. What
    // survives is the top-level assembly.
    std::map<std::string, int32_t> internals;
    for (const auto &row : rows)
    {
        const auto u32 = UnicodeConvert::detail::utf8ToUtf32(row.element);
        if (u32.size() != 1)
        {
            continue;
        }
        for (const auto &inner : components_by_cp(static_cast<uint32_t>(u32[0])))
        {
            ++internals[inner];
        }
    }
    std::vector<Search::KanjiPlacedComponent> parts;
    for (const auto &row : rows)
    {
        if (auto it = internals.find(row.element); it != internals.end() && it->second > 0)
        {
            --it->second; // an internal of another part, not a part itself
            continue;
        }
        parts.push_back(row);
    }
    return parts;
}

std::vector<Search::KanjiRadicalAnswer> GraphicsSearch::radical_stroke_answers_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    // Each radical-marked GROUP is its own answer; the strokes under it
    // are that answer's key. Never union them (去: 土 nelson + 厶 tradit).
    struct Marked
    {
        std::string num;
        Search::KanjiRadicalAnswer answer;
    };
    std::vector<Marked> marked;
    try
    {
        static constexpr const char SQL[] = "SELECT groupNUM, element, radical FROM KanjiVG_group "
                                            "WHERE groupID=? AND radical IS NOT NULL "
                                            "AND radical != '' AND element != '';";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp));
        while (query.executeStep())
        {
            Marked m;
            m.num = query.getColumn(0).getString();
            m.answer.element = query.getColumn(1).getString();
            m.answer.kind = query.getColumn(2).getString();
            // The named radical becomes a CARD; only a kanji can be one.
            const auto u32 = UnicodeConvert::detail::utf8ToUtf32(m.answer.element);
            const bool isKanji =
                u32.size() == 1 && ((u32[0] >= 0x3400 && u32[0] <= 0x9FFF) || (u32[0] >= 0xF900 && u32[0] <= 0xFAFF));
            if (isKanji)
            {
                marked.push_back(std::move(m));
            }
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_EXCEPTION("Exception", e);
        return {};
    }
    if (marked.empty())
    {
        return {}; // KanjiVG flags no usable radical; Cut has no answer
    }

    // Stroke→groups rows: the shipped table first, the raw SVG second
    // (the full corpus still has it; the game corpus dropped it but
    // ships the table instead).
    std::vector<DictManagement::KanjiVgStrokeGroup> rows;
    try
    {
        // Range rather than prefix LIKE - see stroke_paths_by_cp. This one
        // is inside radical_stroke_answers_by_cp, 37% of the profiled run.
        static constexpr const char SQL[] = "SELECT strokeID, groups FROM KanjiVG_stroke_group "
                                            "WHERE strokeID >= ? AND strokeID < ?;";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp) + "-s");
        query.bind(2, kvgKey(cp) + "-t");
        while (query.executeStep())
        {
            rows.push_back({query.getColumn(0).getString(), query.getColumn(1).getString()});
        }
    }
    catch (const SQLite::Exception &) // NOLINT(bugprone-empty-catch) an expected state, not an error
    {                                 //-V565

        // No such table: an older corpus. The SVG path below still works.
    }
    if (rows.empty())
    {
        if (const std::string svg = svg_by_cp(cp); !svg.empty())
        {
            rows = DictManagement::strokeGroupsFromKanjiVgSvg(base64_decode(svg));
        }
    }

    for (const auto &row : rows)
    {
        const auto s = row.strokeID.rfind("-s");
        if (s == std::string::npos)
        {
            continue;
        }
        int32_t ordinal = 0;
        const char *digits = row.strokeID.data() + s + 2;
        const auto parsed = std::from_chars(digits, row.strokeID.data() + row.strokeID.size(), ordinal);
        if (parsed.ec != std::errc{} || ordinal <= 0)
        {
            continue;
        }
        for (auto &m : marked)
        {
            if (row.groups.find("," + m.num + ",") != std::string::npos)
            {
                m.answer.strokes.push_back(ordinal - 1);
            }
        }
    }

    // Classical first: the teach line names answers[0], so "general"
    // outranks "tradit" outranks "nelson" (and everything else trails).
    const auto rank = [](const std::string &kind)
    {
        return kind == "general" ? 0 : kind == "tradit" ? 1 : kind == "nelson" ? 2 : 3;
    };

    // ONE component, many fragments: KanjiVG draws an enclosure in two
    // runs (四's 囗 is strokes 1–2 and then the closing 5, kvg:part 1
    // and 2), so the same element carries the radical flag twice. Those
    // are pieces of ONE answer, not two — a field .jkg line showed the
    // complete square failed against its own halves:
    //   T 四>囗 missed picked:1,2,5 key:[囗=1,2 | 囗=5]
    // Merge marked groups by element into one stroke set; DIFFERENT
    // elements (去's 土 and 厶) stay separate answers, as D17b ruled.
    std::vector<Search::KanjiRadicalAnswer> answers;
    for (auto &m : marked)
    {
        if (m.answer.strokes.empty())
        {
            continue;
        }
        const auto fragment = std::find_if(answers.begin(), answers.end(), [&](const Search::KanjiRadicalAnswer &a)
                                           { return a.element == m.answer.element; });
        if (fragment != answers.end())
        {
            fragment->strokes.insert(fragment->strokes.end(), m.answer.strokes.begin(), m.answer.strokes.end());
            if (rank(m.answer.kind) < rank(fragment->kind))
            {
                fragment->kind = m.answer.kind;
            }
        }
        else
        {
            answers.push_back(std::move(m.answer));
        }
    }
    for (auto &answer : answers)
    {
        std::sort(answer.strokes.begin(), answer.strokes.end());
        answer.strokes.erase(std::unique(answer.strokes.begin(), answer.strokes.end()), answer.strokes.end());
    }
    std::stable_sort(answers.begin(), answers.end(),
                     [&](const auto &a, const auto &b) { return rank(a.kind) < rank(b.kind); });
    return answers;
}

std::vector<std::string> GraphicsSearch::radicals_by_cp(uint32_t cp) const
{
    RECORD_CALL();
    LOG_DEBUG("Searchig for radicals for codepoint {:x}", cp);
    try
    {
        static constexpr const char SQL[] = "SELECT SVG FROM KanjiVG WHERE KVG=?;";
        auto &query = stmtCache_.get(*base_->getDatabase(), SQL);
        query.bind(1, kvgKey(cp));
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