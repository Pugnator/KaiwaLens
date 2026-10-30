/**
 * @file tst_lemma_parity.cc
 * @brief One surface, three answers: the stemmer's best plain form, the
 *        analyzer's dictionary form, and the word card's first entry
 *        (GRAMMAR-CPP-SWEEP 2026-09-29, finding 2).
 *
 * Each path has its own candidate generation and ranking, so the same
 * surface can get different lemmas in the grammar window and on the card.
 * This pins what each path answers for a representative set, and says why
 * wherever they differ on purpose. A change that makes one path disagree
 * with the others fails here, and the table printed on failure shows all
 * three answers.
 */
#include <gtest/gtest.h>

#include "../dict_requirements.hh"
#include "kaiwa_snippet.hh"

#include <dict_search.hh>
#include <nihongo/grammar/stemmer.hh>
#include <nihongo/grammar/word_analyzer.hh>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

struct Answers
{
    std::string stemmer;
    std::string analyzer;
    std::string card;
};

/// The card's first entry, written as the card heads it: its first kanji
/// writing, or its first reading for a kana word. By id, through JMdict:
/// the card fills in its words' text later than buildSnippetCard.
std::string cardLemma(Search::DictSearch &search, const std::string &surface)
{
    const SnippetInfo info = buildSnippetCard(search, surface, /*includeExamples=*/false);
    if (info.getWords().empty())
    {
        return {};
    }
    const uint32_t id = info.getWords().front().getId();
    const auto kanji = search.jmdict->kanji_by_id(id);
    if (!kanji.empty())
    {
        return kanji.front();
    }
    const auto readings = search.jmdict->reading_by_id(id);
    return readings.empty() ? std::string() : readings.front();
}

class LemmaParity : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::UniDic);
        search = std::make_unique<Search::DictSearch>();
    }

    void TearDown() override
    {
        if (SnippetProcessor::exists())
        {
            SnippetProcessor::get().stop();
        }
    }

    Answers answersFor(const std::string &surface)
    {
        Answers a;
        Grammar::Stemmer stemmer;
        stemmer.setWord(surface);
        a.stemmer = stemmer.bestPlainForm();
        a.analyzer = analyzer.analyze(surface).dictionary_form;
        a.card = cardLemma(*search, surface);
        return a;
    }

    std::unique_ptr<Search::DictSearch> search;
    Grammar::WordAnalyzer analyzer;
};

/// The JMdict entries @p lemma names. A noun + する compound (勉強する) has
/// no entry of its own: JMdict lists the noun, and so does the card.
std::vector<uint32_t> entriesOf(Search::DictSearch &search, const std::string &lemma)
{
    std::vector<uint32_t> ids = search.jmdict->id_by_kanji(lemma);
    const auto byReading = search.jmdict->id_by_reading(lemma);
    ids.insert(ids.end(), byReading.begin(), byReading.end());
    constexpr std::string_view kSuru = "\xe3\x81\x99\xe3\x82\x8b"; // する
    if (ids.empty() && lemma.ends_with(kSuru) && lemma.size() > kSuru.size())
    {
        return entriesOf(search, lemma.substr(0, lemma.size() - kSuru.size()));
    }
    return ids;
}

struct Case
{
    const char *surface;
    const char *lemma; ///< What every path should answer.
    /// Set where the analyzer answers differently on purpose, or known and
    /// not yet decided; the reason is in the comment beside the case.
    const char *analyzerLemma = nullptr;
};

TEST_F(LemmaParity, TheThreePathsAgree)
{
    const std::vector<Case> cases = {
        {"\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\x9f", "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"}, // 食べた 食べる
        {"\xe9\xa3\x9f\xe3\x81\xb9\xe3\x81\xa6", "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"}, // 食べて 食べる
        {"\xe6\x9b\xb8\xe3\x81\x8b\xe3\x82\x8c\xe3\x81\x9f", "\xe6\x9b\xb8\xe3\x81\x8f"}, // 書かれた 書く
        // 行った: 行く or 行う. The stemmer picks 行く by UniDic frequency; the
        // card used to put 行う first, by JMdict's.
        {"\xe8\xa1\x8c\xe3\x81\xa3\xe3\x81\x9f", "\xe8\xa1\x8c\xe3\x81\x8f"},
        // 向いています: the lexicalised 向いている is its own entry, and the
        // card used to prefer 向く.
        {"\xe5\x90\x91\xe3\x81\x84\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99",
         "\xe5\x90\x91\xe3\x81\x84\xe3\x81\xa6\xe3\x81\x84\xe3\x82\x8b"},
        // 読ませる: causative of 読む, or potential of 読ます. The analyzer's
        // own ranking answered 読ます until it read the stemmer's pick
        // (spec 030 T045); now all three answer 読む.
        {"\xe8\xaa\xad\xe3\x81\xbe\xe3\x81\x9b\xe3\x82\x8b", "\xe8\xaa\xad\xe3\x82\x80"},
        {"\xe9\xab\x98\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f", "\xe9\xab\x98\xe3\x81\x84"}, // 高かった 高い
        {"\xe9\xab\x98\xe3\x81\x8f\xe3\x81\xaa\xe3\x81\x84", "\xe9\xab\x98\xe3\x81\x84"}, // 高くない 高い
        {"\xe9\xab\x98\xe3\x81\x8f\xe3\x81\xaa\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f",
         "\xe9\xab\x98\xe3\x81\x84"},                                                     // 高くなかった
        {"\xe9\xab\x98\xe3\x81\x8b\xe3\x82\x8d\xe3\x81\x86", "\xe9\xab\x98\xe3\x81\x84"}, // 高かろう 高い
        {"\xe3\x82\x88\xe3\x81\x8b\xe3\x81\xa3\xe3\x81\x9f", "\xe3\x82\x88\xe3\x81\x84"}, // よかった よい
        {"\xe7\xbe\x8e\xe3\x81\x97\xe3\x81\x8f", "\xe7\xbe\x8e\xe3\x81\x97\xe3\x81\x84"}, // 美しく 美しい
        // な-adjectives: the card answered 静 ("quiet") for 静かな, and the
        // stemmer 静かなる, until the forms were Lua's (finding 2).
        {"\xe9\x9d\x99\xe3\x81\x8b\xe3\x81\xaa", "\xe9\x9d\x99\xe3\x81\x8b"},                         // 静かな 静か
        {"\xe9\x9d\x99\xe3\x81\x8b\xe3\x81\xa0\xe3\x81\xa3\xe3\x81\x9f", "\xe9\x9d\x99\xe3\x81\x8b"}, // 静かだった
        {"\xe3\x81\x8d\xe3\x82\x8c\xe3\x81\x84\xe3\x81\xaa", "\xe3\x81\x8d\xe3\x82\x8c\xe3\x81\x84"}, // きれいな
        {"\xe5\x8b\x89\xe5\xbc\xb7\xe3\x81\x97\xe3\x81\x9f",
         "\xe5\x8b\x89\xe5\xbc\xb7\xe3\x81\x99\xe3\x82\x8b"},                             // 勉強した 勉強する
        {"\xe6\x84\x9b\xe3\x81\x99\xe3\x82\x8b", "\xe6\x84\x9b\xe3\x81\x99\xe3\x82\x8b"}, // 愛する
        {"\xe3\x81\xa7\xe3\x81\x8d\xe3\x82\x8b", "\xe3\x81\xa7\xe3\x81\x8d\xe3\x82\x8b"}, // できる
        {"\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x89\xe3\x82\x8c\xe3\x82\x8b",
         "\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b"},                             // 食べられる
        {"\xe8\x81\x9e\xe3\x81\x84\xe3\x81\xa6", "\xe8\x81\x9e\xe3\x81\x8f"}, // 聞いて 聞く
    };
    for (const auto &c : cases)
    {
        const Answers a = answersFor(c.surface);
        SCOPED_TRACE(std::string(c.surface) + " | stemmer=" + a.stemmer + " | analyzer=" + a.analyzer +
                     " | card=" + a.card);
        EXPECT_EQ(a.stemmer, c.lemma);
        EXPECT_EQ(a.analyzer, c.analyzerLemma ? c.analyzerLemma : c.lemma);
        // The card heads its entry with the entry's own writing (良い for
        // よい, 出来る for できる, 勉強 for 勉強する), so it is compared by
        // entry, not by string.
        const SnippetInfo info = buildSnippetCard(*search, c.surface, /*includeExamples=*/false);
        ASSERT_FALSE(info.getWords().empty()) << "the card found nothing";
        const auto wanted = entriesOf(*search, c.lemma);
        const uint32_t top = info.getWords().front().getId();
        EXPECT_NE(std::find(wanted.begin(), wanted.end(), top), wanted.end()) << "the card leads with another entry";
    }
}

} // namespace

TEST_F(LemmaParity, FollowupLemmaFamiliesReachFacadeAndAnalyzer)
{
    const std::vector<Case> cases = {
        {"\xe3\x81\xa9\xe3\x81\x86\xe3\x81\x97\xe3\x81\xa6\xe3\x81\xbb\xe3\x81\x97\xe3\x81\x84",
         "\xe3\x81\xa9\xe3\x81\x86\xe3\x81\x99\xe3\x82\x8b"},
        {"\xe5\xaf\x84\xe3\x82\x8a\xe5\x80\x92\xe3\x81\x97\xe3\x81\x9f",
         "\xe5\xaf\x84\xe3\x82\x8a\xe5\x80\x92\xe3\x81\x99"},
        {"\xe5\x85\xbc\xe3\x81\xad\xe6\x8f\x83\xe3\x81\x88\xe3\x81\xa6\xe3\x81\x84\xe3\x81\xbe\xe3\x81\x99",
         "\xe5\x85\xbc\xe3\x81\xad\xe6\x8f\x83\xe3\x81\x88\xe3\x82\x8b"},
        {"\xe7\xa7\x91\xe3\x81\x9b\xe3\x82\x89\xe3\x82\x8c\xe3\x81\xa6\xe3\x81\x84\xe3\x82\x8b",
         "\xe7\xa7\x91\xe3\x81\x99\xe3\x82\x8b"},
        {"\xe6\x8c\x87\xe7\xa4\xba\xe3\x81\x97\xe3\x81\x9f", "\xe6\x8c\x87\xe7\xa4\xba\xe3\x81\x99\xe3\x82\x8b"},
        {"\xe7\xa7\xb0\xe3\x81\x95\xe3\x82\x8c\xe3\x82\x8b", "\xe7\xa7\xb0\xe3\x81\x99"},
        {"\xe9\x81\x94\xe3\x81\x97\xe3\x81\xa6\xe3\x81\x84\xe3\x82\x8b", "\xe9\x81\x94\xe3\x81\x99\xe3\x82\x8b"},
    };
    for (const auto &c : cases)
    {
        SCOPED_TRACE(c.surface);
        Grammar::Stemmer stemmer;
        stemmer.setWord(c.surface);
        EXPECT_EQ(stemmer.bestPlainForm(), c.lemma);
        EXPECT_EQ(analyzer.analyze(c.surface).dictionary_form, c.lemma);
    }
}

/// A word nothing validates has no plain form, not the first guess: 本, から
/// and the katakana word the dictionary lacks came back as 本る, からる and
/// グレズリーる, because BaseStemmer filled Lua's empty answer with the first
/// unvalidated candidate (found writing the engine paper, 2026-10-30).
TEST_F(LemmaParity, AWordNothingValidatesHasNoPlainForm)
{
    const std::vector<Case> cases = {
        {"\xe6\x9c\xac", "\xe6\x9c\xac\xe3\x82\x8b"},
        {"\xe3\x81\x8b\xe3\x82\x89", "\xe3\x81\x8b\xe3\x82\x89\xe3\x82\x8b"},
        {"\xe3\x82\xb0\xe3\x83\xac\xe3\x82\xba\xe3\x83\xaa\xe3\x83\xbc",
         "\xe3\x82\xb0\xe3\x83\xac\xe3\x82\xba\xe3\x83\xaa\xe3\x83\xbc\xe3\x82\x8b"},
    };
    for (const auto &c : cases)
    {
        SCOPED_TRACE(c.surface);
        Grammar::Stemmer stemmer;
        stemmer.setWord(c.surface);
        EXPECT_EQ(stemmer.bestPlainForm(), "");
        EXPECT_EQ(stemmer.getStemmed(), c.surface);
        EXPECT_NE(analyzer.analyze(c.surface).dictionary_form, c.lemma);
    }
}
