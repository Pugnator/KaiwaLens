/**
 * @file tst_conjugated_forms.cc
 * @brief The stored conjugation tables (spec 015 A003, spec 032 T052-T054).
 *
 * ConjugatedForms is built once, by kaiwa_cli --update --dict=CONJUGATIONS,
 * through the same Lua generators the analyzer runs. These tests hold the
 * stored rows to the generators, so a table built before a rule changed
 * cannot quietly disagree with what the rules now say.
 *
 * Needs the corpus with the table; skips without it, saying how to build it.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "settings/manager.hh"

#include <SQLiteCpp/SQLiteCpp.h>

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace
{
using Rows = std::vector<std::pair<std::string, std::string>>; // method, form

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
            GTEST_SKIP() << "No ConjugatedForms in the corpus (kaiwa_cli --update --dict=CONJUGATIONS)";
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
