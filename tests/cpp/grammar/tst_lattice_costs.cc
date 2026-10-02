/**
 * @file tst_lattice_costs.cc
 * @brief The UniDic lattice chooses its path from in-memory costs and reads
 *        the rows of the morphemes it kept after; the answers must be the
 *        ones it gave when it read every row at every position (2026-10-01).
 *
 * The reference is the same Lemmatizer over a source that only answers
 * commonPrefixes - the SQL query the lattice used - so that
 * IUniDicSource's defaults derive the costs and rows from it. Run on real
 * Tatoeba sentences; skips without UniDic and Tatoeba.
 */
#include <gtest/gtest.h>

#include "dict_search.hh"
#include "dicts/unidic_joins.hh"
#include "settings/manager.hh"
#include <SQLiteCpp/SQLiteCpp.h>
#include "kaiwalens.hh"
#include "nihongo/grammar/lemmatizer.hh"
#include "nihongo/grammar/unidic_lemmatizer_source.hh"
#include "nihongo/unicode_convert.hh"

#include <algorithm>
#include <string>
#include <vector>

namespace
{
/// The UniDic source with only the SQL query: costs and rows come from
/// IUniDicSource's defaults over commonPrefixes.
class RowsOnlySource final : public Grammar::IUniDicSource
{
  public:
    explicit RowsOnlySource(const Grammar::UniDicLemmatizerSource &inner) : inner_(inner)
    {
    }
    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        return inner_.lookup(surface);
    }
    std::string longestPrefix(std::string_view text) const override
    {
        return inner_.longestPrefix(text);
    }
    std::vector<Grammar::MorphCandidate> commonPrefixes(std::string_view text) const override
    {
        return inner_.commonPrefixes(text);
    }

  private:
    const Grammar::UniDicLemmatizerSource &inner_;
};

/// The UniDic source with the joining costs switched off (spec 033): the
/// unigram search these tests guard, on a corpus that has the tables too.
class WithoutJoins final : public Grammar::IUniDicSource
{
  public:
    explicit WithoutJoins(const Grammar::UniDicLemmatizerSource &inner) : inner_(inner)
    {
    }
    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        return inner_.lookup(surface);
    }
    std::string longestPrefix(std::string_view text) const override
    {
        return inner_.longestPrefix(text);
    }
    std::vector<Grammar::MorphCandidate> commonPrefixes(std::string_view text) const override
    {
        return inner_.commonPrefixes(text);
    }
    std::vector<std::pair<std::size_t, std::int32_t>> commonPrefixCosts(std::string_view text) const override
    {
        return inner_.commonPrefixCosts(text);
    }
    Grammar::MorphCandidate morpheme(std::string_view surface) const override
    {
        return inner_.morpheme(surface);
    }

  private:
    const Grammar::UniDicLemmatizerSource &inner_;
};

std::string describe(const std::vector<Grammar::LemmaResult> &morphemes)
{
    std::string out;
    for (const auto &m : morphemes)
    {
        out += m.surface + "/" + m.lemma + "/" + m.reading + "/" + m.pos + "/" + m.conjugation_type + "/" +
               m.conjugation_form + (m.found ? "" : "?") + " ";
    }
    return out;
}

class LatticeCostsTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (DictManagement::isUniDicEmpty() || DictManagement::isTatoebaDictEmpty())
        {
            GTEST_SKIP() << "UniDic or Tatoeba not populated; skipping lattice tests.";
        }
        search = Search::DictSearch::sharedInstance();
        for (uint32_t id = 5000; sentences.size() < 300 && id < 6000; ++id)
        {
            const std::string sentence = search->example->tatoeba_example(id);
            if (!sentence.empty())
            {
                sentences.push_back(sentence);
            }
        }
        sentences.push_back("JLPTで「0点」になることがある？");
        sentences.push_back("柿を3～4個食べたら胃は大丈夫？");
    }

    Search::DictSearch::Ptr search;
    std::vector<std::string> sentences;
};

// Every position of every sentence: the costs from memory are the costs the
// query gives, prefix for prefix.
TEST_F(LatticeCostsTest, CostsFromMemoryAreTheQuerysCosts)
{
    const Grammar::UniDicLemmatizerSource source(search->unidict.get());
    const RowsOnlySource reference(source);
    std::size_t positions = 0;
    for (const auto &sentence : sentences)
    {
        const std::u32string cp = UnicodeConvert::detail::utf8ToUtf32(sentence);
        for (std::size_t i = 0; i < cp.size(); ++i)
        {
            const std::string rest = UnicodeConvert::detail::utf32ToUtf8(cp.substr(i));
            auto fast = source.commonPrefixCosts(rest);
            auto slow = reference.commonPrefixCosts(rest);
            std::sort(fast.begin(), fast.end());
            std::sort(slow.begin(), slow.end());
            EXPECT_EQ(fast, slow) << rest;
            ++positions;
        }
    }
    EXPECT_GT(positions, 1000u);
}

// The lattice's answer, morpheme for morpheme and field for field, on word
// costs alone (with joining costs the answers change by design, spec 033).
TEST_F(LatticeCostsTest, TheLatticeAnswersAsItDid)
{
    const Grammar::UniDicLemmatizerSource source(search->unidict.get());
    const WithoutJoins unigram(source);
    const RowsOnlySource reference(source);
    const Grammar::Lemmatizer fast(unigram);
    const Grammar::Lemmatizer slow(reference);
    for (const auto &sentence : sentences)
    {
        EXPECT_EQ(describe(fast.analyze(sentence)), describe(slow.analyze(sentence))) << sentence;
    }
}

// Spec 033 T009: the joining costs the analyser reads are the corpus's
// tables, as the contract lays them out. Skipped on a corpus without them.
TEST_F(LatticeCostsTest, JoinCostReadsTheTables)
{
    if (!search->unidict->has_joins())
    {
        GTEST_SKIP() << "This corpus has no joining tables (kaiwa_cli --derive-word-joins).";
    }
    SQLite::Database db(Settings::getMainDatabasePath(), SQLite::OPEN_READONLY);
    DictManagement::WordJoins::Tables tables;
    std::string why;
    ASSERT_TRUE(DictManagement::WordJoins::read(db, tables, why)) << why;
    std::size_t nonzero = 0;
    for (std::int32_t right = 0; right < 2000; right += 37)
    {
        for (std::int32_t left = 0; left < 2000; left += 41)
        {
            EXPECT_EQ(search->unidict->join_cost(right, left), tables.cost(right, left));
            nonzero += tables.cost(right, left) != 0;
        }
    }
    EXPECT_GT(nonzero, 100u);
    // Exact where both contexts are kept.
    ASSERT_FALSE(tables.keptRight.empty());
    ASSERT_FALSE(tables.keptLeft.empty());
    EXPECT_EQ(search->unidict->join_cost(tables.keptRight[0], tables.keptLeft[0]), tables.exactCosts[0]);
}

// Spec 033 T004: every row of a surface comes with its contexts, not only the
// cheapest one. 来 is a noun, a prefix and the stem of 来る in UniDic, with
// different contexts each; the row a path keeps is found again by them.
TEST_F(LatticeCostsTest, RowsCarryTheirContexts)
{
    const std::vector<Search::UniDicPrefixRow> rows = search->unidict->common_prefix_rows("来た");
    std::vector<Search::UniDicPrefixRow> ki;
    for (const auto &row : rows)
    {
        if (row.codepoints == 1)
        {
            ki.push_back(row);
        }
    }
    ASSERT_GE(ki.size(), 2u) << "来 should have rows of more than one context";
    bool differ = false;
    for (const auto &row : ki)
    {
        differ = differ || row.left_id != ki.front().left_id || row.right_id != ki.front().right_id;
        const auto m = search->unidict->morpheme_by_contexts("来", row.left_id, row.right_id);
        ASSERT_TRUE(m.has_value());
        EXPECT_EQ(m->left_id, row.left_id);
        EXPECT_EQ(m->right_id, row.right_id);
        EXPECT_EQ(m->cost, row.cost);
    }
    EXPECT_TRUE(differ);
    // The surface's cost from memory is still the lowest of its rows.
    const auto costs = search->unidict->common_prefix_costs("来た");
    for (const auto &[codepoints, cost] : costs)
    {
        if (codepoints == 1)
        {
            std::int32_t lowest = ki.front().cost;
            for (const auto &row : ki)
            {
                lowest = std::min(lowest, row.cost);
            }
            EXPECT_EQ(cost, lowest);
        }
    }
}

// Spec 034 T014: the source gives the lattice the character classes (from
// char_classes.lua) and each class's unknown-word rows (from the corpus's
// UniDicUnknown), with contexts the joining tables group.
TEST_F(LatticeCostsTest, UnknownRowsCarryTheirContexts)
{
    const Grammar::UniDicLemmatizerSource source(search->unidict.get());
    const Grammar::CharClasses *classes = source.charClasses();
    if (!classes)
    {
        GTEST_SKIP() << "The character classes could not be read from Lua.";
    }
    if (search->unidict->unknown_rows()->empty())
    {
        GTEST_SKIP() << "This corpus has no UniDicUnknown (kaiwa_cli --derive-word-joins).";
    }
    const std::uint8_t katakana = classes->classOf(U'ポ');
    EXPECT_EQ(classes->classes[katakana].name, "KATAKANA");
    EXPECT_TRUE(classes->classes[katakana].invoke);
    const auto &rows = source.unknownRows(katakana);
    ASSERT_FALSE(rows.empty());
    for (const Grammar::UnknownRow &row : rows)
    {
        EXPECT_GT(row.left_id, 0);
        EXPECT_GT(row.right_id, 0);
        EXPECT_FALSE(row.pos1.empty());
    }
    EXPECT_EQ(classes->classes[classes->classOf(U'A')].name, "ALPHA");
    EXPECT_EQ(classes->classes[classes->classOf(U'\U0001F600')].name, "DEFAULT");
}
} // namespace
