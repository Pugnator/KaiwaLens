/**
 * @file tst_segmenter.cc
 * @brief Segmenter::words on the real corpus: the words every surface shows.
 *
 * Until 2026-10-01 the overlay, the watch strip, the card and kaiwa_cli
 * --tokenize each split a line their own way. These cases pin the one way,
 * on the line that was reported, and the entry ids the words carry. They
 * need JMdict and UniDic (the scan's boundary guard reads UniDic) and skip
 * without them.
 */

#include <gtest/gtest.h>

#include "dict_search.hh"
#include "kaiwalens.hh"
#include "nihongo/segmenter.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/unicode_convert.hh"

#include <memory>
#include <string>
#include <vector>

namespace
{
class SegmenterTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (DictManagement::isJmDictEmpty() || DictManagement::isUniDicEmpty())
        {
            GTEST_SKIP() << "JMdict or UniDic not populated; skipping segmenter tests.";
        }
        search = Search::DictSearch::sharedInstance();
    }

    std::vector<std::string> texts(const std::string &line)
    {
        std::vector<std::string> out;
        for (const auto &word : Segmenter::words(line, *search))
        {
            out.push_back(word.text);
        }
        return out;
    }

    std::optional<std::uint32_t> idOf(const std::string &headword)
    {
        const Tokenizer::JMDictTokenizerDict dict(search->jmdict.get());
        return dict.lookupId(UnicodeConvert::detail::utf8ToUtf32(headword));
    }

    Search::DictSearch::Ptr search;
};

// The report of 2026-10-01: an overlay read なるこ (鳴子, "clapper") and
// stranded と. なる ends where UniDic's morpheme does; ことがある is one
// expression.
TEST_F(SegmenterTest, TheReportedLine)
{
    EXPECT_EQ(texts("JLPTで「0点」になることがある？"),
              (std::vector<std::string>{"JLPT", "で", "「0", "点", "」", "に", "なる", "ことがある", "？"}));
}

// The words cover the line end to end, in codepoints, with nothing dropped:
// the card's example sentences rebuild the sentence from them.
TEST_F(SegmenterTest, WordsCoverTheLine)
{
    const std::string line = "昨日、友達と映画を見に行きました。";
    const auto words = Segmenter::words(line, *search);
    ASSERT_FALSE(words.empty());
    std::size_t at = 0;
    std::string rebuilt;
    for (const auto &word : words)
    {
        EXPECT_EQ(word.start, at) << word.text;
        at = word.end;
        rebuilt += word.text;
    }
    EXPECT_EQ(at, UnicodeConvert::detail::utf8ToUtf32(line).size());
    EXPECT_EQ(rebuilt, line);
}

// A known word carries the entry of the headword the scan validated it
// with: 食べたら is 食べる's, and a サ変 compound is listed under its noun.
TEST_F(SegmenterTest, AnInflectedWordCarriesItsHeadwordsEntry)
{
    const auto taberu = Segmenter::words("食べたら", *search);
    ASSERT_EQ(taberu.size(), 1u);
    EXPECT_TRUE(taberu[0].known);
    EXPECT_EQ(taberu[0].dict_id, idOf("食べる"));

    const auto benkyou = Segmenter::words("勉強しています", *search);
    ASSERT_EQ(benkyou.size(), 1u);
    EXPECT_TRUE(benkyou[0].known);
    EXPECT_EQ(benkyou[0].dict_id, idOf("勉強"));
}

// What is no word stays text, unknown and without an entry.
TEST_F(SegmenterTest, TextNoWordTakesIsUnknown)
{
    const auto words = Segmenter::words("ABC 123", *search);
    ASSERT_EQ(words.size(), 1u);
    EXPECT_EQ(words[0].text, "ABC 123");
    EXPECT_FALSE(words[0].known);
    EXPECT_FALSE(words[0].dict_id.has_value());
}
} // namespace
