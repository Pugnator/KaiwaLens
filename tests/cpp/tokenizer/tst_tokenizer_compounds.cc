/**
 * @file tst_tokenizer_compounds.cc
 * @brief Compounds UniDic splits and JMdict lists whole (spec 015 B003,
 *        E002; spec 032 T051, research R14).
 *
 * UniDic cuts text into short units: 自動販売機 arrives as 自動|販売|機.
 * Spec 013 built the merge that rejoins them into the longest JMdict word
 * (MeCabTokenizer::Options::merge_compounds). These tests check that claim
 * on sentences a learner meets, and what the card then offers for the
 * compound: the whole word first, its parts after (spec 032 US9 scenario 4).
 *
 * What the test found (2026-10-02): the merge works, and the card led with
 * the whole word, but offered none of its parts - 自動販売機 showed only
 * 自動販売機. The card reads words from the Lua scan (Segmenter::words),
 * which takes a compound whole, so UniDic's split never reached it. The fix:
 * Segmenter::parts gives UniDic's short units, and buildSnippetCard ranks
 * them last (MatchRank::CompoundPart) when the looked-up text is one word.
 *
 * Needs JMdict and the MeCab dictionary a normal install keeps beside the
 * corpus (<db>/unidic-mecab; kaiwa_cli --fetch-mecab-dic); skips without
 * either, saying which.
 */

#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "dict_search.hh"
#include "kaiwa_snippet.hh"
#include "nihongo/tokenizer.hh"
#include "nihongo/tokenizer_dicts.hh"
#include "nihongo/tokenizer_factory.hh"
#ifdef KAIWA_HAS_MECAB
#include "nihongo/mecab_tokenizer.hh"
#endif

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#ifdef KAIWA_HAS_MECAB
namespace
{
struct CompoundCase
{
    const char *sentence;
    const char *compound;
};

// UTF-8 as escapes, as in tst_snippet_ranking.cc.
const std::vector<CompoundCase> kCases = {
    // 自動販売機でジュースを買った
    {"\xe8\x87\xaa\xe5\x8b\x95\xe8\xb2\xa9\xe5\xa3\xb2\xe6\xa9\x9f\xe3\x81\xa7\xe3\x82\xb8\xe3\x83\xa5\xe3\x83\xbc"
     "\xe3\x82\xb9\xe3\x82\x92\xe8\xb2\xb7\xe3\x81\xa3\xe3\x81\x9f",
     "\xe8\x87\xaa\xe5\x8b\x95\xe8\xb2\xa9\xe5\xa3\xb2\xe6\xa9\x9f"},
    // 携帯電話を忘れました
    {"\xe6\x90\xba\xe5\xb8\xaf\xe9\x9b\xbb\xe8\xa9\xb1\xe3\x82\x92\xe5\xbf\x98\xe3\x82\x8c\xe3\x81\xbe\xe3\x81\x97"
     "\xe3\x81\x9f",
     "\xe6\x90\xba\xe5\xb8\xaf\xe9\x9b\xbb\xe8\xa9\xb1"},
    // 明日の天気予報を見た
    {"\xe6\x98\x8e\xe6\x97\xa5\xe3\x81\xae\xe5\xa4\xa9\xe6\xb0\x97\xe4\xba\x88\xe5\xa0\xb1\xe3\x82\x92\xe8\xa6\x8b"
     "\xe3\x81\x9f",
     "\xe5\xa4\xa9\xe6\xb0\x97\xe4\xba\x88\xe5\xa0\xb1"},
    // 図書館で本を読みます
    {"\xe5\x9b\xb3\xe6\x9b\xb8\xe9\xa4\xa8\xe3\x81\xa7\xe6\x9c\xac\xe3\x82\x92\xe8\xaa\xad\xe3\x81\xbf\xe3\x81\xbe"
     "\xe3\x81\x99",
     "\xe5\x9b\xb3\xe6\x9b\xb8\xe9\xa4\xa8"},
    // 誕生日おめでとう
    {"\xe8\xaa\x95\xe7\x94\x9f\xe6\x97\xa5\xe3\x81\x8a\xe3\x82\x81\xe3\x81\xa7\xe3\x81\xa8\xe3\x81\x86",
     "\xe8\xaa\x95\xe7\x94\x9f\xe6\x97\xa5"},
};

std::vector<std::string> surfaces(const std::vector<Tokenizer::Token> &tokens)
{
    std::vector<std::string> out;
    out.reserve(tokens.size());
    for (const auto &token : tokens)
    {
        out.push_back(token.text);
    }
    return out;
}

std::string joined(const std::vector<std::string> &words)
{
    std::string out;
    for (const auto &word : words)
    {
        out += (out.empty() ? "" : "|") + word;
    }
    return out;
}

class CompoundSentences : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        dicdir = Tokenizer::mecabDictionaryDir();
        if (dicdir.empty())
        {
            GTEST_SKIP() << "No MeCab dictionary at <db>/unidic-mecab (kaiwa_cli --fetch-mecab-dic)";
        }
        search = std::make_unique<Search::DictSearch>();
        dict = std::make_unique<Tokenizer::JMDictTokenizerDict>(search->jmdict.get());
        Tokenizer::MeCabTokenizer::Options options;
        options.dicdir = dicdir;
        options.merge_compounds = false;
        raw = std::make_unique<Tokenizer::MeCabTokenizer>(options, dict.get());
        options.merge_compounds = true;
        merging = std::make_unique<Tokenizer::MeCabTokenizer>(options, dict.get());
        ASSERT_TRUE(raw->ok()) << raw->error();
        ASSERT_TRUE(merging->ok()) << merging->error();
    }

    void TearDown() override
    {
        // buildSnippetCard starts the SnippetProcessor's worker; see
        // tst_snippet_ranking.cc.
        if (SnippetProcessor::exists())
        {
            SnippetProcessor::get().stop();
        }
    }

    std::string dicdir;
    std::unique_ptr<Search::DictSearch> search;
    std::unique_ptr<Tokenizer::JMDictTokenizerDict> dict;
    std::unique_ptr<Tokenizer::MeCabTokenizer> raw;
    std::unique_ptr<Tokenizer::MeCabTokenizer> merging;
};
} // namespace

/// The premise: UniDic alone cuts each compound into parts.
TEST_F(CompoundSentences, UniDicSplitsThem)
{
    for (const auto &c : kCases)
    {
        const auto words = surfaces(raw->tokenize(c.sentence));
        EXPECT_EQ(std::find(words.begin(), words.end(), c.compound), words.end())
            << c.compound << " already whole in " << joined(words);
    }
}

/// The merge rejoins each into the one word JMdict lists.
TEST_F(CompoundSentences, TheMergeJoinsThem)
{
    for (const auto &c : kCases)
    {
        const auto tokens = merging->tokenize(c.sentence);
        const auto found = std::find_if(tokens.begin(), tokens.end(),
                                        [&c](const Tokenizer::Token &t) { return t.text == c.compound; });
        ASSERT_NE(found, tokens.end()) << c.compound << " not merged in " << joined(surfaces(tokens));
        EXPECT_TRUE(found->known && found->dict_id.has_value()) << c.compound << " merged but not resolved";
    }
}

/// The card for a compound leads with the whole word and offers its parts
/// after it.
TEST_F(CompoundSentences, TheCardOffersTheWholeWordThenItsParts)
{
    for (const auto &c : kCases)
    {
        // By entry id, as tst_snippet_ranking.cc does: a WordInfo's
        // spellings are filled in later, by the processor's worker.
        const SnippetInfo info = buildSnippetCard(*search, c.compound, /*includeExamples=*/false);
        ASSERT_FALSE(info.getWords().empty()) << c.compound;
        std::vector<std::string> shown;
        for (const auto &word : info.getWords())
        {
            const auto kanji = search->jmdict->kanji_by_id(word.getId());
            shown.push_back(kanji.empty() ? std::to_string(word.getId()) : kanji.front());
        }
        const auto rankOf = [&](const std::string &writing)
        {
            const auto ids = search->jmdict->id_by_kanji(writing);
            const auto at = std::find_if(info.getWords().begin(), info.getWords().end(), [&ids](const WordInfo &w)
                                         { return std::find(ids.begin(), ids.end(), w.getId()) != ids.end(); });
            return at == info.getWords().end() ? std::string::npos
                                               : static_cast<std::size_t>(at - info.getWords().begin());
        };
        EXPECT_EQ(rankOf(c.compound), 0U) << c.compound << ": the card shows " << joined(shown);
        for (const auto &part : raw->tokenize(c.compound))
        {
            if (!part.known)
            {
                continue;
            }
            const std::size_t rank = rankOf(part.text);
            EXPECT_NE(rank, std::string::npos)
                << c.compound << ": its part " << part.text << " is not offered; the card shows " << joined(shown);
            EXPECT_GT(rank, 0U) << c.compound << ": its part " << part.text << " leads";
        }
    }
}
#endif
