/**
 * @file tst_lemmatizer.cc
 * @brief Unit tests for Grammar::Lemmatizer (UniDic-primary deconjugation).
 *
 * Written test-first (RED) — covers tasks B004 (lemmatize) and B001 (analyze /
 * segmentation). All tests use a MockUniDic; no database needed.
 *
 * Phase 1 — direct lemmatization (single surface):
 *   L1..L8
 * Phase 3 — analyze() segmentation:
 *   S1..S4
 */

#include <gtest/gtest.h>

#include "mock_unidic.hh"
#include "nihongo/grammar/lemmatizer.hh"

#include <algorithm>
#include <map>
#include <string_view>
#include <vector>

using Grammar::LemmaResult;
using Grammar::Lemmatizer;

// ════════════════════════════════════════════════════════════
// Mock dictionary used across most tests
// ════════════════════════════════════════════════════════════
static MockUniDic makeDict()
{
    return MockUniDic{
        {"食べ", {"食べる", "タベル", "動詞", "一段", "連用形"}},
        {"食べる", {"食べる", "タベル", "動詞", "一段", "終止形"}},
        {"行っ", {"行く", "イク", "動詞", "五段-カ行", "連用形"}},
        {"行く", {"行く", "イク", "動詞", "五段-カ行", "終止形"}},
        {"し", {"する", "スル", "動詞", "サ変", "連用形"}},
        {"する", {"する", "スル", "動詞", "サ変", "終止形"}},
        {"高く", {"高い", "タカイ", "形容詞", "形容詞", "連用形"}},
        {"高い", {"高い", "タカイ", "形容詞", "形容詞", "終止形"}},
        {"猫", {"猫", "ネコ", "名詞", "", ""}},
        {"勉強", {"勉強", "ベンキョウ", "名詞", "", ""}},
        {"まし", {"ます", "マス", "助動詞", "助動詞-マス", "連用形"}},
        {"ます", {"ます", "マス", "助動詞", "助動詞-マス", "終止形"}},
        {"た", {"た", "タ", "助動詞", "助動詞-タ", "終止形"}},
        {"て", {"て", "テ", "助詞", "", ""}},
        {"い", {"いる", "イル", "動詞", "一段", "連用形"}},
    };
}

// ════════════════════════════════════════════════════════════
// Phase 1 — direct lemmatization
// ════════════════════════════════════════════════════════════

// L1 — ichidan verb conjugated form → lemma (終止形)
TEST(Lemmatizer, IchidanConjugatedToLemma)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("食べ");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "食べる");
    EXPECT_EQ(r.pos, "動詞");
    EXPECT_EQ(r.conjugation_form, "連用形");
}

// L2 — godan verb conjugated form → lemma
TEST(Lemmatizer, GodanConjugatedToLemma)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("行っ");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "行く");
    EXPECT_EQ(r.conjugation_type, "五段-カ行");
}

// L3 — suru conjugated form → lemma
TEST(Lemmatizer, SuruConjugatedToLemma)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("し");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "する");
}

// L4 — i-adjective conjugated form → lemma
TEST(Lemmatizer, IAdjConjugatedToLemma)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("高く");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "高い");
    EXPECT_EQ(r.pos, "形容詞");
}

// L5 — noun: lemma equals surface
TEST(Lemmatizer, NounLemmaEqualsSurface)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("猫");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "猫");
    EXPECT_EQ(r.pos, "名詞");
}

// L6 — citation form (終止形 already the lemma) passes through cleanly
TEST(Lemmatizer, CitationFormPassThrough)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("食べる");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "食べる");
}

// L7 — OOV: found=false, lemma == surface (caller's OOV fallback handles it)
TEST(Lemmatizer, OovReturnsFalse)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("踊っ");
    EXPECT_FALSE(r.found);
    EXPECT_EQ(r.lemma, "踊っ"); // pass-through
}

// F1 — OOV with fallback: found=true, via_fallback=true, lemma from fallback
TEST(Lemmatizer, OovWithFallbackSetsViaFallback)
{
    auto d = makeDict(); // "踊っ" not in dict
    Lemmatizer lem(d, [](std::string_view) -> std::string { return "踊る"; });
    auto r = lem.lemmatize("踊っ");
    EXPECT_TRUE(r.found);
    EXPECT_EQ(r.lemma, "踊る");
    EXPECT_TRUE(r.via_fallback);
    EXPECT_EQ(r.surface, "踊っ");
}

// L8 — empty input
TEST(Lemmatizer, EmptyInput)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto r = lem.lemmatize("");
    EXPECT_FALSE(r.found);
    EXPECT_TRUE(r.lemma.empty());
}

// ════════════════════════════════════════════════════════════
// Phase 3 — analyze() segmentation
// ════════════════════════════════════════════════════════════

// S1 — single known morpheme
TEST(Lemmatizer, AnalyzeSingleMorpheme)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto t = lem.analyze("猫");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].lemma, "猫");
}

// S2 — 勉強しています decomposes correctly (the case that beat max-matching)
TEST(Lemmatizer, AnalyzeVerbChain)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    auto t = lem.analyze("勉強しています");
    // 勉強 / し / て / い / ます
    ASSERT_GE(t.size(), 3u);
    // Leading noun
    EXPECT_EQ(t[0].lemma, "勉強");
    // The する morpheme ("し") → lemma する
    auto it = std::find_if(t.begin(), t.end(), [](const LemmaResult &r) { return r.lemma == "する"; });
    EXPECT_NE(it, t.end()) << "Expected lemma 'する' in analysis of 勉強しています";
}

// S3 — longest-match greedily takes the longest known prefix first
TEST(Lemmatizer, AnalyzeLongestMatchFirst)
{
    // "食べる" is 3 chars; "食べ" is 2 chars. greedy should take "食べる".
    auto d = makeDict();
    Lemmatizer lem(d);
    auto t = lem.analyze("食べる");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].lemma, "食べる");
}

// S4 — OOV character emitted as single unknown morpheme, rest continues
TEST(Lemmatizer, AnalyzeOovFallsBackToSingleCodepoint)
{
    auto d = makeDict();
    Lemmatizer lem(d);
    // "猫X猫": 猫 is known, X is OOV, 猫 is known
    auto t = lem.analyze("猫X猫");
    ASSERT_EQ(t.size(), 3u);
    EXPECT_EQ(t[0].lemma, "猫");
    EXPECT_FALSE(t[1].found);
    EXPECT_EQ(t[2].lemma, "猫");
}

// A source that, like the corpus's, finds a word by its lemma when no row
// has it as a surface: the corpus answers チ with the row 池 (lemma チ), and
// 抑 with そもそも (spec 034 R2).
namespace
{
class LemmaMatchingUniDic final : public MockUniDic
{
  public:
    using MockUniDic::MockUniDic;

    Search::UniDicEntry lookup(std::string_view surface) const override
    {
        if (surface == "チ")
        {
            Search::UniDicEntry r;
            r.surface = "池";
            r.lemma = "チ";
            r.lemma_reading = "チ";
            r.pos1 = "名詞";
            r.found = true;
            return r;
        }
        return MockUniDic::lookup(surface);
    }
};
} // namespace

// A morpheme's surface is the text it covers, whatever row answered it: the
// analysis of a line spells the line (spec 034 R2; test-s119, パク・チウォン).
TEST(Lemmatizer, SurfaceIsTheTextItCovers)
{
    LemmaMatchingUniDic d{{"ウォン", {"ウォン", "ウォン", "名詞", "", "", 3000}}};
    Lemmatizer lem(d);
    EXPECT_EQ(lem.lemmatize("チ").surface, "チ");
    std::string spelled;
    for (const LemmaResult &r : lem.analyze("チウォン"))
    {
        spelled += r.surface;
    }
    EXPECT_EQ(spelled, "チウォン");
}

// Words the dictionary lacks (spec 034): a source with two character
// classes, as char_classes.lua gives them - KATAKANA tries an unknown word
// even where a dictionary word starts and groups a run; HIRAGANA groups but
// does not try where a word starts - and one unknown-word row each.
namespace
{
class UnknownWordsUniDic final : public MockUniDic
{
  public:
    UnknownWordsUniDic(std::initializer_list<std::pair<std::string, Entry>> entries, std::int32_t katakanaCost,
                       std::int32_t hiraganaCost)
        : MockUniDic(entries)
    {
        classes_.classes = {{"DEFAULT", false, true, 0}, {"KATAKANA", true, true, 2}, {"HIRAGANA", false, true, 2}};
        classes_.defaultClass = 0;
        classes_.classOfCp.assign(0x10000, 0);
        classes_.kindsOf.assign(0x10000, 1u);
        for (char32_t c = 0x30A1; c <= 0x30FF; ++c)
        {
            classes_.classOfCp[c] = 1;
            classes_.kindsOf[c] = 1u << 1;
        }
        for (char32_t c = 0x3041; c <= 0x309F; ++c)
        {
            classes_.classOfCp[c] = 2;
            classes_.kindsOf[c] = 1u << 2;
        }
        rows_ = {{}, {{1, 1, katakanaCost, "名詞"}}, {{2, 2, hiraganaCost, "名詞"}}};
    }

    const Grammar::CharClasses *charClasses() const override
    {
        return &classes_;
    }

    const std::vector<Grammar::UnknownRow> &unknownRows(std::uint8_t cls) const override
    {
        return rows_[cls];
    }

    /// Add a NUMERIC class for ASCII digits whose run is one word.
    void makeDigitsWhole()
    {
        classes_.classes.push_back({"NUMERIC", true, true, 0, true});
        const auto numeric = static_cast<std::uint8_t>(classes_.classes.size() - 1);
        for (char32_t c = U'0'; c <= U'9'; ++c)
        {
            classes_.classOfCp[c] = numeric;
            classes_.kindsOf[c] = 1u << numeric;
        }
        rows_.push_back({{3, 3, 8000, "名詞"}});
    }

  private:
    Grammar::CharClasses classes_;
    std::vector<std::vector<Grammar::UnknownRow>> rows_;
};

std::string joined(const std::vector<LemmaResult> &results)
{
    std::string out;
    for (const LemmaResult &r : results)
    {
        out += (out.empty() ? "" : "|") + r.surface;
    }
    return out;
}
} // namespace

// A run of unknown katakana is one word, not a row of fallback characters.
TEST(Lemmatizer, UnknownRunBeatsSingleCharacters)
{
    UnknownWordsUniDic d{{{"が", {"が", "ガ", "助詞", "", "", 3000}}}, 6000, 9000};
    Lemmatizer lem(d);
    const auto t = lem.analyze("グレズリーが");
    EXPECT_EQ(joined(t), "グレズリー|が");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_FALSE(t[0].found);
    EXPECT_EQ(t[0].lemma, "グレズリー");
    EXPECT_EQ(t[0].pos, "名詞");
}

// The dictionary's words beside it keep their own reading.
TEST(Lemmatizer, DictionaryWordBesideUnknownKeepsItsReading)
{
    UnknownWordsUniDic d{{{"が", {"が", "ガ", "助詞", "", "", 3000}},
                          {"来", {"来る", "クル", "動詞", "カ行変格", "連用形", 4000}},
                          {"た", {"た", "タ", "助動詞", "助動詞-タ", "終止形", 3000}}},
                         6000,
                         9000};
    Lemmatizer lem(d);
    const auto t = lem.analyze("グレズリーが来た");
    EXPECT_EQ(joined(t), "グレズリー|が|来|た");
    ASSERT_EQ(t.size(), 4u);
    EXPECT_EQ(t[2].lemma, "来る");
    EXPECT_TRUE(t[2].found);
}

// A class without invoke offers nothing where a dictionary word starts,
// however cheap its unknown word would be.
TEST(Lemmatizer, NoInvokeAddsNothingWhereAWordStarts)
{
    UnknownWordsUniDic d{{{"ねこ", {"ねこ", "ネコ", "名詞", "", "", 7000}}}, 6000, 1};
    Lemmatizer lem(d);
    const auto t = lem.analyze("ねこ");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].surface, "ねこ");
    EXPECT_TRUE(t[0].found);
}

// Spec 037: a class whose run is one word (digits). Each digit is a cheap
// dictionary word, and still the run is not cut.
TEST(Lemmatizer, AWholeRunIsNotCut)
{
    UnknownWordsUniDic d{{{"2", {"2", "ニ", "名詞", "", "", 100}},
                          {"0", {"0", "ゼロ", "名詞", "", "", 100}},
                          {"1", {"1", "イチ", "名詞", "", "", 100}},
                          {"年", {"年", "ネン", "名詞", "", "", 3000}}},
                         6000,
                         9000};
    d.makeDigitsWhole();
    Lemmatizer lem(d);
    EXPECT_EQ(joined(lem.analyze("2010年")), "2010|年");
}

// ════════════════════════════════════════════════════════════
// Phase 3b — minimum-cost lattice segmentation (Tier 1)
//
// Dictionary where the greedy longest match is WRONG: して (そして) and
// います (坐す) are real but rare/high-cost; the correct split threads the
// cheaper single morphemes し/て/い/ます.
// ════════════════════════════════════════════════════════════
static MockUniDic makeLatticeDict()
{
    return MockUniDic{
        // surface, {lemma, reading, pos1, conj_type, conj_form, cost}
        {"勉強", {"勉強", "ベンキョウ", "名詞", "", "", 5000}},
        {"し", {"する", "スル", "動詞", "サ変", "連用形", 4000}},
        {"して", {"そして", "ソシテ", "接続詞", "", "", 10000}}, // trap (longer, costlier)
        {"て", {"て", "テ", "助詞", "", "", 3000}},
        {"い", {"いる", "イル", "動詞", "一段", "連用形", 5000}},
        {"います", {"坐す", "イマス", "動詞", "五段-サ行", "終止形", 12000}}, // trap
        {"ます", {"ます", "マス", "助動詞", "助動詞-マス", "終止形", 3000}},
    };
}

// LATT1 — the 勉強しています case: min-cost path avoids そして / 坐す
TEST(Lemmatizer, LatticePrefersMinCostOverLongest)
{
    auto d = makeLatticeDict();
    Lemmatizer lem(d);
    auto t = lem.analyze("勉強しています");

    // Expected: 勉強 / し / て / い / ます  (5 morphemes)
    ASSERT_EQ(t.size(), 5u);
    EXPECT_EQ(t[0].lemma, "勉強");
    EXPECT_EQ(t[1].lemma, "する");
    EXPECT_EQ(t[2].surface, "て");
    EXPECT_EQ(t[3].lemma, "いる");
    EXPECT_EQ(t[4].lemma, "ます");

    // The traps must NOT appear.
    for (const auto &r : t)
    {
        EXPECT_NE(r.lemma, "そして");
        EXPECT_NE(r.lemma, "坐す");
    }
}

// LATT2 — many cheap morphemes beat one expensive long morpheme
TEST(Lemmatizer, LatticeSplitsWhenPartsAreCheaper)
{
    MockUniDic d{
        {"山田", {"山田", "ヤマダ", "名詞", "", "", 9000}},
        {"山", {"山", "ヤマ", "名詞", "", "", 2000}},
        {"田", {"田", "タ", "名詞", "", "", 2000}},
    };
    Lemmatizer lem(d);
    auto t = lem.analyze("山田");
    // 山(2000)+田(2000)=4000 < 山田(9000)
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].lemma, "山");
    EXPECT_EQ(t[1].lemma, "田");
}

// LATT3 — one cheap long morpheme beats splitting into pricey parts
TEST(Lemmatizer, LatticeKeepsWholeWhenCheaper)
{
    MockUniDic d{
        {"東京", {"東京", "トウキョウ", "名詞", "", "", 3000}},
        {"東", {"東", "ヒガシ", "名詞", "", "", 4000}},
        {"京", {"京", "キョウ", "名詞", "", "", 4000}},
    };
    Lemmatizer lem(d);
    auto t = lem.analyze("東京");
    // 東京(3000) < 東(4000)+京(4000)=8000
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].lemma, "東京");
}

// Spec 033 T005: a source without joining costs - every mock, and an old
// corpus - is searched as before: one row a surface, contexts 0.
TEST(Lemmatizer, DefaultSourceKeepsToday)
{
    auto d = makeLatticeDict();
    EXPECT_FALSE(d.hasJoins());
    EXPECT_EQ(d.joinCost(7, 9), 0);
    for (const auto &row : d.commonPrefixRows("勉強しています"))
    {
        EXPECT_EQ(row.left_id, 0);
        EXPECT_EQ(row.right_id, 0);
    }
    Lemmatizer lem(d);
    auto t = lem.analyze("勉強しています");
    ASSERT_EQ(t.size(), 5u);
    EXPECT_EQ(t[0].lemma, "勉強");
    EXPECT_EQ(t[1].lemma, "する");
}

namespace
{
/// A source with contexts and joining costs (spec 033): rows are (surface,
/// left, right, cost, lemma), joins a table; the rest from MockUniDic.
class JoiningUniDic final : public MockUniDic
{
  public:
    struct Row
    {
        std::string surface;
        std::int32_t left;
        std::int32_t right;
        std::int32_t cost;
        std::string lemma;
    };
    JoiningUniDic(std::vector<Row> rows, std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> joins)
        : MockUniDic{}, rows_(std::move(rows)), joins_(std::move(joins))
    {
    }
    bool hasJoins() const override
    {
        return true;
    }
    std::vector<Grammar::LatticeRow> commonPrefixRows(std::string_view text) const override
    {
        std::vector<Grammar::LatticeRow> out;
        for (const Row &row : rows_)
        {
            if (text.substr(0, row.surface.size()) == row.surface)
            {
                out.push_back({UnicodeConvert::detail::utf8ToUtf32(row.surface).size(), row.left, row.right, row.cost});
            }
        }
        return out;
    }
    std::int32_t joinCost(std::int32_t rightId, std::int32_t leftId) const override
    {
        const auto it = joins_.find({rightId, leftId});
        return it == joins_.end() ? 0 : it->second;
    }
    Grammar::MorphCandidate morphemeByContexts(std::string_view surface, std::int32_t leftId,
                                               std::int32_t rightId) const override
    {
        for (const Row &row : rows_)
        {
            if (row.surface == surface && row.left == leftId && row.right == rightId)
            {
                Grammar::MorphCandidate c;
                c.surface = row.surface;
                c.lemma = row.lemma;
                c.cost = row.cost;
                return c;
            }
        }
        return {};
    }

  private:
    std::vector<Row> rows_;
    std::map<std::pair<std::int32_t, std::int32_t>, std::int32_t> joins_;
};
} // namespace

// Spec 033 T012: the cheaper first word loses when it joins badly. 飛 the
// prefix (cheap) + ん + だ against 飛ん the verb stem (dearer) + だ: by word
// costs alone the prefix path wins; with the joins, the verb's.
TEST(Lemmatizer, AJoinChangesThePath)
{
    // Contexts: 1 prefix, 2 verb stem, 3 interjection ん, 4 the auxiliary だ.
    JoiningUniDic d(
        {
            {"飛", 1, 1, 1000, "飛(prefix)"},
            {"ん", 3, 3, 1000, "ん"},
            {"飛ん", 2, 2, 4000, "飛ぶ"},
            {"だ", 4, 4, 1000, "た"},
        },
        {
            {{1, 3}, 6000}, // a prefix followed by ん: unlikely
            {{3, 4}, 3000},
            {{2, 4}, -500}, // a verb stem followed by だ: likely
        });
    Lemmatizer lem(d);
    auto t = lem.analyze("飛んだ");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].lemma, "飛ぶ");
    EXPECT_EQ(t[1].lemma, "た");
}

// Spec 037 US2: the readings within a margin of the best, cheapest first.
// せず alone: せ the causative auxiliary + ず is cheapest, as UniDic has it;
// せ the verb 為る + ず costs a little more; せず as a noun far more.
TEST(Lemmatizer, ReadingsWithinAMargin)
{
    // Contexts: 1 the auxiliary せ, 2 the verb せ, 3 ず, 4 a noun.
    JoiningUniDic d(
        {
            {"せ", 1, 1, 1000, "せる"},
            {"せ", 2, 2, 1500, "為る"},
            {"ず", 3, 3, 500, "ず"},
            {"せず", 4, 4, 5000, "せず"},
        },
        {
            {{1, 3}, 0},
            {{2, 3}, 200},
        });
    Lemmatizer lem(d);

    const auto near = lem.readings("せず", 1000);
    ASSERT_EQ(near.size(), 2u);
    EXPECT_EQ(near[0].cost, 1500);
    ASSERT_EQ(near[0].morphemes.size(), 2u);
    EXPECT_EQ(near[0].morphemes[0].lemma, "せる");
    EXPECT_EQ(near[1].cost, 2200);
    ASSERT_EQ(near[1].morphemes.size(), 2u);
    EXPECT_EQ(near[1].morphemes[0].lemma, "為る");
    EXPECT_EQ(near[1].morphemes[1].lemma, "ず");

    // The first is analyze()'s path; a narrower margin keeps only it.
    const auto best = lem.analyze("せず");
    ASSERT_EQ(best.size(), 2u);
    EXPECT_EQ(best[0].lemma, "せる");
    ASSERT_EQ(lem.readings("せず", 500).size(), 1u);
    EXPECT_EQ(lem.readings("せず", 100000).size(), 3u);
    EXPECT_TRUE(lem.readings("", 1000).empty());
}

// LATT4 — on a cost tie, prefer fewer morphemes (longer match)
TEST(Lemmatizer, LatticeTieBreaksToFewerMorphemes)
{
    MockUniDic d{
        {"AB", {"AB", "", "名詞", "", "", 4000}},
        {"A", {"A", "", "名詞", "", "", 2000}},
        {"B", {"B", "", "名詞", "", "", 2000}},
    };
    Lemmatizer lem(d);
    auto t = lem.analyze("AB");
    // 4000 == 2000+2000 → tie → prefer the single AB node
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].lemma, "AB");
}
