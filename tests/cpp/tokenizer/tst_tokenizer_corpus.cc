/**
 * @file tst_tokenizer_corpus.cc
 * @brief Golden segmentation corpus over the real JMdict (issue #270).
 *
 * Hand-written expected segmentations for realistic subtitle/news sentences.
 * Every option profile is scored with boundary F1 (micro-averaged) so the
 * long-standing question "do bidirectional / frequency_weighted earn their
 * place?" is answered by data, and regressions in tokenizer changes show up
 * as a falling score, not an anecdote.
 *
 * The corpus is *golden truth*, not implementation truth: expected
 * segmentations are the linguistically sensible word-level split (content
 * words separated from particles; verb chains split as し|て|います). The
 * suite asserts a floor under the measured score of the shipping profile, so
 * it never demands perfection — it demands no regression.
 *
 * Skips (does not fail) when JMdict is not populated, like the integration
 * suite. Also prints a latency summary per profile (seeds issue #272).
 */

#include <gtest/gtest.h>

#include "dict_search.hpp"
#include "kaiwalens.hpp"
#include "nihongo/tokenizer.hpp"
#include "nihongo/tokenizer_dicts.hpp"
#ifdef KAIWA_HAS_MECAB
#include "nihongo/mecab_tokenizer.hpp"
#include <cstdlib>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif
#endif
#include "nihongo/unicode_convert.hpp"
#include "nihongo/grammar/unidic_lemmatizer_source.hpp"

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <memory>
#include <set>
#include <string>
#include <vector>

using Tokenizer::JMDictTokenizerDict;
using Tokenizer::MaxMatchTokenizer;
using Tokenizer::Options;

namespace
{
struct CorpusSentence
{
    const char *text;
    std::vector<const char *> expected;
};

// ── Golden corpus ────────────────────────────────────────────────────────
// Subtitle-style dialogue, simple news prose, mixed scripts, numbers.
const std::vector<CorpusSentence> kCorpus = {
    // Basic copula/particle sentences
    {"私は学生です", {"私", "は", "学生", "です"}},
    {"これはペンです", {"これ", "は", "ペン", "です"}},
    {"今日は天気がいいですね", {"今日", "は", "天気", "が", "いい", "です", "ね"}},
    {"猫が好きです", {"猫", "が", "好き", "です"}},
    {"明日も学校に行きます", {"明日", "も", "学校", "に", "行き", "ます"}},

    // Verb chains (the greedy-matching failure class; morph_recheck target)
    {"日本語を勉強しています", {"日本語", "を", "勉強", "し", "て", "い", "ます"}},
    {"手紙を書いています", {"手紙", "を", "書い", "て", "い", "ます"}},
    {"ご飯を食べました", {"ご飯", "を", "食べ", "まし", "た"}},
    {"映画を見ていた", {"映画", "を", "見", "て", "い", "た"}},
    {"友達を待っている", {"友達", "を", "待っ", "て", "いる"}},

    // Longest-match discipline
    {"東京都に住んでいます", {"東京都", "に", "住ん", "で", "い", "ます"}},
    {"日本語能力試験を受けます", {"日本語能力試験", "を", "受け", "ます"}},

    // Katakana loanwords + mixed script
    {"コンピュータを使います", {"コンピュータ", "を", "使い", "ます"}},
    {"テレビでニュースを見ます", {"テレビ", "で", "ニュース", "を", "見", "ます"}},
    {"メールを送ってください", {"メール", "を", "送っ", "て", "ください"}},

    // Subtitle-style dialogue
    {"何をしているの", {"何", "を", "し", "て", "いる", "の"}},
    {"ちょっと待ってください", {"ちょっと", "待っ", "て", "ください"}},
    {"本当にありがとう", {"本当に", "ありがとう"}},
    {"大丈夫ですか", {"大丈夫", "です", "か"}},
    {"分かりました", {"分かり", "まし", "た"}},
    {"そうですね", {"そう", "です", "ね"}},
    {"行かなければならない", {"行か", "なけれ", "ば", "なら", "ない"}},

    // News-style prose
    {"政府は新しい政策を発表した", {"政府", "は", "新しい", "政策", "を", "発表", "し", "た"}},
    {"経済成長が続いている", {"経済", "成長", "が", "続い", "て", "いる"}},
    {"来週から気温が下がるでしょう", {"来週", "から", "気温", "が", "下がる", "でしょう"}},

    // Numbers, punctuation, latin
    {"3人の子供がいます", {"3", "人", "の", "子供", "が", "い", "ます"}},
    {"駅まで10分かかります", {"駅", "まで", "10", "分", "かかり", "ます"}},
    {"OKです、行きましょう。", {"OK", "です", "、", "行き", "ましょう", "。"}},

    // Adjectives
    {"この店は安くて美味しい", {"この", "店", "は", "安く", "て", "美味しい"}},
    {"高い建物が見える", {"高い", "建物", "が", "見える"}},
};

std::size_t cpLen(const std::string &utf8)
{
    return UnicodeConvert::detail::utf8ToUtf32(utf8).size();
}

/// Internal boundary positions (codepoint offsets) implied by a token list.
std::set<std::size_t> boundaries(const std::vector<std::string> &tokens)
{
    std::set<std::size_t> out;
    std::size_t pos = 0;
    for (std::size_t i = 0; i + 1 < tokens.size(); ++i)
    {
        pos += cpLen(tokens[i]);
        out.insert(pos);
    }
    return out;
}

struct ProfileScore
{
    std::string name;
    double precision = 0.0;
    double recall = 0.0;
    double f1 = 0.0;
    int exactSentences = 0;
    double totalMs = 0.0;
};

// Templated on the tokenizer type (#317): anything with a
// words(string_view) -> vector<string> whose surfaces concatenate back to the
// input can be scored on the same table. Construction happens at the call
// site, outside the timed region, for every profile alike.
template <typename Tokenizer> ProfileScore scoreProfile(const std::string &name, const Tokenizer &tk)
{
    std::size_t truePositive = 0, predicted = 0, expected = 0;
    int exact = 0;

    const auto t0 = std::chrono::steady_clock::now();
    for (const auto &sentence : kCorpus)
    {
        const std::vector<std::string> words = tk.words(sentence.text);

        std::vector<std::string> expectedTokens;
        expectedTokens.reserve(sentence.expected.size());
        for (const char *tok : sentence.expected)
        {
            expectedTokens.emplace_back(tok);
        }

        const auto predB = boundaries(words);
        const auto expB = boundaries(expectedTokens);

        predicted += predB.size();
        expected += expB.size();
        for (std::size_t b : predB)
        {
            if (expB.count(b) != 0)
            {
                ++truePositive;
            }
        }
        if (words == expectedTokens)
        {
            ++exact;
        }
    }
    const auto t1 = std::chrono::steady_clock::now();

    ProfileScore score;
    score.name = name;
    score.precision = predicted ? static_cast<double>(truePositive) / static_cast<double>(predicted) : 0.0;
    score.recall = expected ? static_cast<double>(truePositive) / static_cast<double>(expected) : 0.0;
    score.f1 = (score.precision + score.recall) > 0.0
                   ? 2.0 * score.precision * score.recall / (score.precision + score.recall)
                   : 0.0;
    score.exactSentences = exact;
    score.totalMs = std::chrono::duration<double, std::milli>(t1 - t0).count();
    return score;
}

void printScore(const ProfileScore &s)
{
    printf("[corpus] %-28s F1=%.3f  P=%.3f  R=%.3f  exact=%d/%zu  (%.1f ms total, %.2f ms/sentence)\n", s.name.c_str(),
           s.f1, s.precision, s.recall, s.exactSentences, kCorpus.size(), s.totalMs,
           s.totalMs / static_cast<double>(kCorpus.size()));
}

class TokenizerCorpusTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        if (DictManagement::isJmDictEmpty())
        {
            GTEST_SKIP() << "JMdict not populated; skipping tokenizer corpus tests.";
        }
        search = std::make_unique<Search::DictSearch>();
    }

    Search::DictSearch::Ptr search;
};

// Floors just below the measured scores of the shipping configurations
// (morph_recheck+freq: F1=0.922; freq-only, without UniDic: F1=0.856, when
// these were set). Raise them when the tokenizer improves; a drop below the
// line is a regression, not noise.
constexpr double kFloorWithUniDic = 0.90;
constexpr double kFloorWithoutUniDic = 0.82;

TEST_F(TokenizerCorpusTest, ProfileComparison)
{
    ASSERT_NE(search, nullptr);
    JMDictTokenizerDict dict(search->jmdict.get());

    std::vector<ProfileScore> scores;

    {
        Options opts; // particle_aware on by default
        scores.push_back(scoreProfile("default", MaxMatchTokenizer(dict, opts)));
    }
    {
        Options opts;
        opts.bidirectional = true;
        scores.push_back(scoreProfile("bidirectional", MaxMatchTokenizer(dict, opts)));
    }
    {
        Options opts;
        opts.frequency_weighted = true;
        scores.push_back(scoreProfile("frequency_weighted", MaxMatchTokenizer(dict, opts)));
    }
    {
        Options opts;
        opts.bidirectional = true;
        opts.frequency_weighted = true;
        scores.push_back(scoreProfile("bidir+freq", MaxMatchTokenizer(dict, opts)));
    }

    const bool haveUniDic = search->unidict && !DictManagement::isUniDicEmpty();
    if (haveUniDic)
    {
        Grammar::UniDicLemmatizerSource morphSrc(search->unidict.get());
        Options opts;
        opts.morph_recheck = true;
        scores.push_back(scoreProfile("default+morph_recheck", MaxMatchTokenizer(dict, opts, &morphSrc)));

        Options both;
        both.morph_recheck = true;
        both.frequency_weighted = true;
        scores.push_back(scoreProfile("morph_recheck+freq", MaxMatchTokenizer(dict, both, &morphSrc)));
    }

    printf("[corpus] %zu sentences, boundary-F1 per option profile:\n", kCorpus.size());
    for (const auto &score : scores)
    {
        printScore(score);
    }

    // The shipping configuration (what tokenizeForDisplay uses) must hold the
    // floor: morph_recheck+frequency_weighted when UniDic is present,
    // frequency_weighted otherwise.
    const std::string shipping = haveUniDic ? "morph_recheck+freq" : "frequency_weighted";
    const double floor = haveUniDic ? kFloorWithUniDic : kFloorWithoutUniDic;
    const auto it =
        std::find_if(scores.begin(), scores.end(), [&](const ProfileScore &s) { return s.name == shipping; });
    ASSERT_NE(it, scores.end());
    EXPECT_GE(it->f1, floor) << "Shipping profile '" << shipping << "' regressed below the corpus floor.";
}
#ifdef KAIWA_HAS_MECAB
/**
 * @test #317: MeCab scored on the same corpus, same metric, same table.
 *
 * A separate TEST_F on purpose — its skip conditions (no dicdir configured)
 * must not take the MaxMatch table or the shipping-floor assertion with it,
 * and its rows never participate in that floor: the floor names a MaxMatch
 * profile explicitly.
 *
 * Needs KAIWA_MECAB_DICDIR pointing at a MeCab-format UniDic directory
 * (sys.dic / matrix.bin / char.bin / unk.dic / dicrc). The updater retains
 * one from the UniDic download when dictionaries.UNIDIC.keep_mecab_dic is
 * enabled; any compatible dicdir works for measurement.
 */
TEST_F(TokenizerCorpusTest, MeCabComparison)
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *dicdir = std::getenv("KAIWA_MECAB_DICDIR");
    if (dicdir == nullptr || *dicdir == '\0')
    {
        GTEST_SKIP() << "KAIWA_MECAB_DICDIR not set; skipping MeCab comparison.";
    }

    JMDictTokenizerDict dict(search->jmdict.get());

#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX memBefore{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memBefore),
                         sizeof(memBefore));
#endif

    // Startup cost is the mmap + header validation of a multi-hundred-MB
    // sys.dic — one of the open questions #317 says must be measured, so it
    // is timed explicitly rather than folded into the first parse.
    const auto s0 = std::chrono::steady_clock::now();
    Tokenizer::MeCabTokenizer::Options rawOptions;
    rawOptions.dicdir = dicdir;
    rawOptions.merge_compounds = false;
    const Tokenizer::MeCabTokenizer raw(rawOptions, &dict);
    const auto s1 = std::chrono::steady_clock::now();

    ASSERT_TRUE(raw.ok()) << raw.error()
                          << " — KAIWA_MECAB_DICDIR was set, so an unusable dictionary is a "
                             "failure, not a skip.";

#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS_EX memAfter{};
    GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&memAfter), sizeof(memAfter));
    printf("[corpus] mecab startup: %.1f ms, private bytes delta: %.1f MB\n",
           std::chrono::duration<double, std::milli>(s1 - s0).count(),
           static_cast<double>(memAfter.PrivateUsage - memBefore.PrivateUsage) / (1024.0 * 1024.0));
#else
    printf("[corpus] mecab startup: %.1f ms\n", std::chrono::duration<double, std::milli>(s1 - s0).count());
#endif

    Tokenizer::MeCabTokenizer::Options mergeOptions = rawOptions;
    mergeOptions.merge_compounds = true;
    const Tokenizer::MeCabTokenizer merging(mergeOptions, &dict);
    ASSERT_TRUE(merging.ok()) << merging.error();

    std::vector<ProfileScore> scores;
    scores.push_back(scoreProfile("mecab (short units)", raw));
    scores.push_back(scoreProfile("mecab+merge", merging));

    printf("[corpus] MeCab on the same %zu sentences (informational; not part of the shipping floor):\n",
           kCorpus.size());
    for (const auto &score : scores)
    {
        printScore(score);
    }

    // Not a shipping gate — but if MeCab ever scores WORSE than the flat
    // baseline something is broken in the wrapper (wrong offsets, surfaces
    // not reproducing the input), and that should fail loudly rather than
    // publish a nonsense row.
    for (const auto &score : scores)
    {
        EXPECT_GE(score.f1, 0.80) << score.name << " scored implausibly low — wrapper bug, not model quality.";
    }
}
#endif // KAIWA_HAS_MECAB

} // namespace
