/**
 * @file tst_tokenizer_integration.cc
 * @brief Integration tests for the JMdict-backed tokenizer adapter (B001).
 *
 * These run only when JMdict is already populated in corpus.db3; the suite skips
 * (does not fail) when the dictionary is unavailable, so it is safe on machines
 * without a built corpus.
 */

#include <gtest/gtest.h>

#include "dict_search.hpp"
#include "kaiwalens.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"

#include <cstddef>
#include <memory>

using Tokenizer::JMDictTokenizerDict;
using Tokenizer::MaxMatchTokenizer;

namespace
{
class TokenizerIntegrationTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (DictManagement::isJmDictEmpty())
        {
            GTEST_SKIP() << "JMdict not populated; skipping tokenizer integration tests.";
        }
        search = std::make_unique<Search::DictSearch>();
    }

    Search::DictSearch::Ptr search;
};

// I1 — JMdict adapter tokenizes a real sentence into dictionary words.
TEST_F(TokenizerIntegrationTest, TokenizesRealSentence)
{
    ASSERT_NE(search, nullptr);
    JMDictTokenizerDict dict(search->jmdict.get());
    MaxMatchTokenizer tk(dict);

    auto tokens = tk.tokenize("私は日本語を勉強しています");
    ASSERT_FALSE(tokens.empty());

    std::size_t known = 0;
    bool hasNihongo = false;
    for (const auto &t : tokens)
    {
        if (t.known)
        {
            ++known;
        }
        if (t.text == "日本語")
        {
            hasNihongo = true;
        }
    }
    EXPECT_GT(known, 0u);
    EXPECT_TRUE(hasNihongo);
}

// B001 — JMdict adapter recognizes common words, returns ids, and scores frequency.
TEST_F(TokenizerIntegrationTest, JMDictAdapterMatchesCommonWords)
{
    ASSERT_NE(search, nullptr);
    JMDictTokenizerDict jm(search->jmdict.get());
    EXPECT_TRUE(jm.contains(U"日本語"));
    EXPECT_TRUE(jm.lookupId(U"日本語").has_value());
    EXPECT_GT(jm.frequency(U"日本語"), 0u);
}
} // namespace
