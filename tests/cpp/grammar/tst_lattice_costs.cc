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

// The lattice's answer, morpheme for morpheme and field for field.
TEST_F(LatticeCostsTest, TheLatticeAnswersAsItDid)
{
    const Grammar::UniDicLemmatizerSource source(search->unidict.get());
    const RowsOnlySource reference(source);
    const Grammar::Lemmatizer fast(source);
    const Grammar::Lemmatizer slow(reference);
    for (const auto &sentence : sentences)
    {
        EXPECT_EQ(describe(fast.analyze(sentence)), describe(slow.analyze(sentence))) << sentence;
    }
}
} // namespace
