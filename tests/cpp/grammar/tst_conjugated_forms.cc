/**
 * @file tst_conjugated_forms.cc
 * @brief The stored conjugation tables (spec 015 A003, spec 032 T052-T054).
 *
 * ConjugatedForms is built once, by kaiwa_cli dict update --dict CONJUGATIONS,
 * through the same Lua generators the analyzer runs. These tests hold the
 * stored rows to the generators, so a table built before a rule changed
 * cannot quietly disagree with what the rules now say.
 *
 * The card reads the stored rows (WordAnalyzer::storedTable, through
 * analyze()), and highlights the row a looked-up form is: checked over the
 * grammar corpus's covered families (SC-009), without a window.
 *
 * Needs the corpus with the table; skips without it, saying how to build it.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "luabind/lua_context.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <filesystem>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Rows = std::vector<std::pair<std::string, std::string>>; // method, form

/// A grammar-corpus example: its surface, and whether its family is covered
/// (the corpus records a path by which the engine resolves it).
struct CorpusExample
{
    std::string family;
    std::string surface;
    bool covered = false;
};

/// tests/data/grammar/lavrentiev.lua's examples, read through the shared
/// Lua state as tst_grammar_corpus.cc reads them.
std::vector<CorpusExample> lavrentievExamples()
{
    std::filesystem::path file;
    for (const char *root : {".", "..", "../.."})
    {
        const auto candidate = std::filesystem::path(root) / "tests" / "data" / "grammar" / "lavrentiev.lua";
        if (std::filesystem::exists(candidate))
        {
            file = candidate;
            break;
        }
    }
    std::vector<CorpusExample> out;
    if (file.empty())
    {
        return out;
    }
    LuaScripting::LuaLock lock(LuaScripting::LuaContextManager::getInstance().stateMutex());
    auto *L = LuaScripting::LuaContextManager::getInstance().getLuaState();
    const int32_t top = lua_gettop(L);
    if (luaL_dofile(L, file.string().c_str()) != LUA_OK)
    {
        lua_settop(L, top);
        return out;
    }
    lua_getfield(L, -1, "families");
    const int32_t families = lua_absindex(L, -1);
    for (lua_Integer f = 1; lua_rawgeti(L, families, f) == LUA_TTABLE; ++f)
    {
        const int32_t family = lua_absindex(L, -1);
        lua_getfield(L, family, "id");
        const std::string id = lua_isstring(L, -1) ? lua_tostring(L, -1) : "";
        lua_pop(L, 1);
        lua_getfield(L, family, "coverage");
        bool covered = false;
        if (lua_istable(L, -1))
        {
            lua_getfield(L, -1, "by");
            covered = lua_istable(L, -1) && lua_rawlen(L, -1) > 0;
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
        lua_getfield(L, family, "examples");
        if (lua_istable(L, -1))
        {
            const int32_t examples = lua_absindex(L, -1);
            for (lua_Integer e = 1; lua_rawgeti(L, examples, e) == LUA_TTABLE; ++e)
            {
                lua_getfield(L, -1, "surface");
                if (lua_isstring(L, -1))
                {
                    out.push_back({id, lua_tostring(L, -1), covered});
                }
                lua_pop(L, 2);
            }
            lua_pop(L, 1);
        }
        lua_pop(L, 2);
    }
    lua_settop(L, top);
    return out;
}

class ConjugatedForms : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        corpus = std::make_unique<SQLite::Database>(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
        bool present = false;
        try
        {
            present = corpus->execAndGet("SELECT EXISTS(SELECT 1 FROM ConjugatedForms);").getInt() != 0;
        }
        catch (const SQLite::Exception &)
        {
            present = false;
        }
        if (!present)
        {
            GTEST_SKIP() << "No ConjugatedForms in the corpus (kaiwa_cli dict update --dict CONJUGATIONS)";
        }
        search = std::make_unique<Search::DictSearch>();
    }

    Rows stored(uint32_t id) const
    {
        Rows rows;
        SQLite::Statement query(*corpus, "SELECT method, form FROM ConjugatedForms WHERE entry_id = ? ORDER BY ID;");
        query.bind(1, static_cast<int64_t>(id));
        while (query.executeStep())
        {
            rows.emplace_back(query.getColumn(0).getString(), query.getColumn(1).getString());
        }
        return rows;
    }

    /// What the compiler would store for @p id now: the generator's rows for
    /// the card's headword, or nothing for a table of the dictionary form alone.
    Rows generated(uint32_t id, const std::string &pos)
    {
        const auto kanji = search->jmdict->kanji_by_id(id);
        const auto readings = search->jmdict->reading_by_id(id);
        const std::string headword = !kanji.empty() ? kanji.front() : (!readings.empty() ? readings.front() : "");
        Rows rows;
        for (const auto &row : analyzer.conjugationTable(headword, pos))
        {
            rows.emplace_back(row.method, row.conjugation);
        }
        if (rows.size() < 2)
        {
            rows.clear();
        }
        return rows;
    }

    std::unique_ptr<SQLite::Database> corpus;
    std::unique_ptr<Search::DictSearch> search;
    Grammar::WordAnalyzer analyzer;
};
} // namespace

/// Fifty entries of each part of speech that conjugates, spread across
/// JMdict, stored exactly as the generators make them now - and an entry the
/// generators give a table is never missing from the store.
TEST_F(ConjugatedForms, StoredMatchesGenerated)
{
    constexpr std::size_t kPerClass = 50;
    std::vector<uint32_t> ids;
    {
        SQLite::Statement query(*corpus, "SELECT DISTINCT CAST(entry_id AS INTEGER) FROM POS ORDER BY 1;");
        while (query.executeStep())
        {
            ids.push_back(static_cast<uint32_t>(query.getColumn(0).getInt64()));
        }
    }
    ASSERT_FALSE(ids.empty());

    std::map<std::string, std::size_t> checked; // part of speech -> entries compared
    std::map<std::vector<std::string>, std::string> posOf;
    // A stride through JMdict rather than its first entries, which are all
    // of one era of the file.
    const std::size_t stride = 7;
    for (std::size_t start = 0; start < stride; ++start)
    {
        for (std::size_t i = start; i < ids.size(); i += stride)
        {
            const uint32_t id = ids[i];
            const auto posTexts = search->jmdict->pos_by_id(id);
            auto pos = posOf.find(posTexts);
            if (pos == posOf.end())
            {
                pos = posOf.emplace(posTexts, Grammar::ConjugationTables::entryPos(posTexts)).first;
            }
            if (pos->second.empty() || checked[pos->second] >= kPerClass)
            {
                continue;
            }
            ++checked[pos->second];
            EXPECT_EQ(stored(id), generated(id, pos->second)) << "entry " << id << " (" << pos->second << ")";
        }
    }
    for (const char *pos : {"Ichidan verb", "Godan verb", "Irregular verb", "I-adjective", "Na-adjective"})
    {
        EXPECT_EQ(checked[pos], kPerClass) << pos << ": too few entries to sample";
    }
}

/// What analyze() shows is the entry's stored table, row for row.
TEST_F(ConjugatedForms, TheCardReadsStoredRows)
{
    const auto result = analyzer.analyze("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xaa\xe3\x81\x8b\xe3\x81\xa3"
                                         "\xe3\x81\x9f"); // 食べなかった
    ASSERT_NE(result.entry_id, 0U) << "no stored table for " << result.dictionary_form;
    Rows shown;
    for (const auto &row : result.conjugation_table)
    {
        shown.emplace_back(row.method, row.conjugation);
        EXPECT_FALSE(row.form_label.empty()) << row.method << " has no label";
    }
    EXPECT_EQ(shown, stored(result.entry_id));
    EXPECT_GE(shown.size(), 9U);
    // And the looked-up form is the past negative row.
    const int32_t row = Grammar::conjugationHighlight(result.conjugation_table,
                                                      "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81"
                                                      "\xaa\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f",
                                                      result.conjugation ? result.conjugation->method : "");
    ASSERT_GE(row, 0);
    EXPECT_EQ(result.conjugation_table[static_cast<std::size_t>(row)].method, "pastSimpleNegativeForm");
}

/// SC-009: for every covered family of the grammar corpus whose example is a
/// form its word's table shows, that row is the one highlighted; an example
/// the table does not show (a construction, a polite past) highlights none.
TEST_F(ConjugatedForms, EveryCoveredFamilyHighlightsItsForm)
{
    const auto examples = lavrentievExamples();
    ASSERT_FALSE(examples.empty()) << "tests/data/grammar/lavrentiev.lua not found from "
                                   << std::filesystem::current_path();
    int32_t highlighted = 0;
    int32_t withTable = 0;
    for (const auto &example : examples)
    {
        if (!example.covered)
        {
            continue;
        }
        const auto result = analyzer.analyze(example.surface);
        if (result.conjugation_table.empty())
        {
            continue;
        }
        ++withTable;
        const bool shown = std::ranges::any_of(result.conjugation_table, [&example](const auto &row)
                                               { return row.conjugation == example.surface; });
        const int32_t row = Grammar::conjugationHighlight(result.conjugation_table, example.surface,
                                                          result.conjugation ? result.conjugation->method : "");
        if (shown)
        {
            ASSERT_GE(row, 0) << example.family << ": " << example.surface;
            EXPECT_EQ(result.conjugation_table[static_cast<std::size_t>(row)].conjugation, example.surface)
                << example.family;
            ++highlighted;
        }
        else
        {
            EXPECT_EQ(row, -1) << example.family << ": " << example.surface << " highlights a row it is not";
        }
    }
    std::printf("[conjugated] %d covered examples have a table; %d of them highlight their form\n", withTable,
                highlighted);
    EXPECT_GT(highlighted, 0);
}
