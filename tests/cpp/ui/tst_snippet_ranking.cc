/**
 * @file tst_snippet_ranking.cc
 * @brief Kana lookups answer with the words that are written in kana.
 *
 * A reader hovering こと is reading kana, and what they mean is 事 — the
 * word JMdict tags "usually written using kana alone". Before this, the card
 * led with 琴, the zither, because 琴 is a shade more frequent as a written
 * form and frequency was the only thing the ranking weighed.
 *
 * The correction is a WEIGHT, not an override, and that distinction is the
 * whole reason this file exists. "Kana writings first" taken literally is
 * worse than what it replaces:
 *
 *   とき → 鴇, the Japanese crested ibis, genuinely usually written トキ,
 *          ahead of 時, the word for time
 *   はし → 嘴, a beak, ahead of 橋, a bridge
 *
 * Both are right about the writing and useless to a reader. So the tests
 * below come in pairs: the lookups the bonus is FOR, and the lookups it must
 * not disturb.
 */

#include <gtest/gtest.h>

#include "kaiwa_snippet.hh"
#include "../dict_requirements.hh"

#include <dict_search.hh>

#include <algorithm>
#include <string>
#include <vector>

namespace
{

// UTF-8 as escapes throughout. A Japanese literal that has been through one
// bad save is indistinguishable from a lookup that found nothing, and this
// repo has already lost a day to exactly that.
constexpr const char *kKoto = "\xe3\x81\x93\xe3\x81\xa8";  // こと
constexpr const char *kKotoThing = "\xe4\xba\x8b";         // 事
constexpr const char *kKotoZither = "\xe7\x90\xb4";        // 琴
constexpr const char *kToki = "\xe3\x81\xa8\xe3\x81\x8d";  // とき
constexpr const char *kTokiTime = "\xe6\x99\x82";          // 時
constexpr const char *kHashi = "\xe3\x81\xaf\xe3\x81\x97"; // はし
constexpr const char *kHashiBridge = "\xe6\xa9\x8b";       // 橋
constexpr const char *kMono = "\xe3\x82\x82\xe3\x81\xae";  // もの
constexpr const char *kMonoThing = "\xe7\x89\xa9";         // 物
constexpr const char *kUsuallyKana = "word usually written using kana alone";

/// The card's entries for @p term, most-wanted first, as entry ids.
std::vector<uint32_t> rankedIds(Search::DictSearch &search, const char *term)
{
    // No examples: this is about which entries and in what order, and the
    // example queries are the slow half of building a card.
    const SnippetInfo info = buildSnippetCard(search, term, /*includeExamples=*/false);
    std::vector<uint32_t> ids;
    ids.reserve(info.getWords().size());
    for (const auto &word : info.getWords())
    {
        ids.push_back(word.getId());
    }
    return ids;
}

/// Where @p writing's entry sits in @p ids, or npos.
std::size_t rankOf(Search::DictSearch &search, const std::vector<uint32_t> &ids, const char *writing)
{
    const auto wanted = search.jmdict->id_by_kanji(writing);
    for (std::size_t i = 0; i < ids.size(); ++i)
    {
        if (std::find(wanted.begin(), wanted.end(), ids[i]) != wanted.end())
        {
            return i;
        }
    }
    return std::string::npos;
}

class SnippetRanking : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
        search = std::make_unique<Search::DictSearch>();
    }

    void TearDown() override
    {
        // buildSnippetCard reaches the SnippetProcessor singleton through
        // WordInfo, which starts a worker thread. Its destructor joins, and
        // the loop only leaves on shouldStop_ — without this the test binary
        // would hang at exit rather than fail.
        if (SnippetProcessor::exists())
        {
            SnippetProcessor::get().stop();
        }
    }

    std::unique_ptr<Search::DictSearch> search;
};

} // namespace

// ──────────────────────────────────────────────────────────────────────
// isKanaOnly — the question "is the reader looking at kana?"
// ──────────────────────────────────────────────────────────────────────
TEST(SnippetKanaPredicates, KanaOnlyAcceptsEveryKanaForm)
{
    EXPECT_TRUE(isKanaOnly(kKoto));                                              // こと
    EXPECT_TRUE(isKanaOnly("\xe3\x82\xab\xe3\x82\xbf\xe3\x82\xab\xe3\x83\x8a")); // カタカナ
    // ー is U+30FC, inside the katakana block, and a kana word may end in it.
    EXPECT_TRUE(isKanaOnly("\xe3\x82\xb3\xe3\x83\xbc\xe3\x83\x92\xe3\x83\xbc")); // コーヒー
    // Small kana and the iteration marks are kana too.
    EXPECT_TRUE(isKanaOnly("\xe3\x81\x8d\xe3\x82\x87\xe3\x81\x86")); // きょう
}

TEST(SnippetKanaPredicates, KanaOnlyRejectsAnythingElse)
{
    EXPECT_FALSE(isKanaOnly(kKotoThing)); // 事
    // Mixed is not kana: 食べる is what the okurigana rule is about, and the
    // reader is looking at a kanji.
    EXPECT_FALSE(isKanaOnly("\xe9\xa3\x9f\xe3\x81\xb9\xe3\x82\x8b")); // 食べる
    EXPECT_FALSE(isKanaOnly("word"));
    // Nothing is not kana. An empty snippet must not turn the bonus on for
    // every entry it then finds.
    EXPECT_FALSE(isKanaOnly(""));
}

// ──────────────────────────────────────────────────────────────────────
// isKanaWritten — the question "does the dictionary write this in kana?"
// ──────────────────────────────────────────────────────────────────────
TEST(SnippetKanaPredicates, NoKanjiFormMeansKanaWritten)
{
    EXPECT_TRUE(isKanaWritten({}, {}));
    EXPECT_TRUE(isKanaWritten({}, {"particle"}));
}

TEST(SnippetKanaPredicates, TheTagCarriesEntriesThatDoHaveKanji)
{
    // 事 has a kanji form AND the tag. This is the case the whole change is
    // for: without the tag it is just another kanji word and loses to 琴.
    EXPECT_TRUE(isKanaWritten({kKotoThing}, {kUsuallyKana}));
    EXPECT_FALSE(isKanaWritten({kKotoZither}, {}));
    EXPECT_FALSE(isKanaWritten({kKotoZither}, {"abbreviation", "archaic"}));
}

// ──────────────────────────────────────────────────────────────────────
// The lookups the bonus is for.
// ──────────────────────────────────────────────────────────────────────
TEST_F(SnippetRanking, KanaLookupLeadsWithTheKanaWrittenWord)
{
    const auto ids = rankedIds(*search, kKoto);
    ASSERT_FALSE(ids.empty());

    const std::size_t thing = rankOf(*search, ids, kKotoThing);
    const std::size_t zither = rankOf(*search, ids, kKotoZither);
    ASSERT_NE(thing, std::string::npos) << "\xe4\xba\x8b should be among the entries for \xe3\x81\x93\xe3\x81\xa8";
    ASSERT_NE(zither, std::string::npos);
    EXPECT_LT(thing, zither) << "a reader who hovered kana wants the word written in kana";
}

TEST_F(SnippetRanking, KanaLookupPrefersTheTaggedEntryAmongEqualFrequencies)
{
    // もの: 物 and 者 carry the same frequency score, so before the bonus the
    // order came down to the entry id and 者 won by accident.
    const auto ids = rankedIds(*search, kMono);
    ASSERT_FALSE(ids.empty());
    const std::size_t thing = rankOf(*search, ids, kMonoThing);
    ASSERT_NE(thing, std::string::npos);
    EXPECT_EQ(thing, 0u) << "\xe7\x89\xa9 should lead \xe3\x82\x82\xe3\x81\xae";
}

// ──────────────────────────────────────────────────────────────────────
// The lookups it must not disturb. These are the reason the preference is
// weighted instead of absolute, and they fail if it is ever made absolute.
// ──────────────────────────────────────────────────────────────────────
TEST_F(SnippetRanking, AFrequentKanjiWordStillOutranksARareKanaOne)
{
    // とき: 鴇 (the crested ibis) is tagged usually-kana and is nobody's
    // answer. 時 has no such tag and is everybody's.
    const auto ids = rankedIds(*search, kToki);
    ASSERT_FALSE(ids.empty());
    const std::size_t time = rankOf(*search, ids, kTokiTime);
    ASSERT_NE(time, std::string::npos);
    EXPECT_EQ(time, 0u) << "\xe6\x99\x82 must still lead \xe3\x81\xa8\xe3\x81\x8d";
}

TEST_F(SnippetRanking, ACommonBridgeStillOutranksATaggedBeak)
{
    // はし: 嘴 is tagged usually-kana and sits a whole frequency band below
    // 橋. The bonus is 12; that gap is 44.
    const auto ids = rankedIds(*search, kHashi);
    ASSERT_FALSE(ids.empty());
    const std::size_t bridge = rankOf(*search, ids, kHashiBridge);
    ASSERT_NE(bridge, std::string::npos);
    EXPECT_EQ(bridge, 0u) << "\xe6\xa9\x8b must still lead \xe3\x81\xaf\xe3\x81\x97";
}

// ──────────────────────────────────────────────────────────────────────
// A kanji lookup is not a kana lookup, and pays nothing for this.
// ──────────────────────────────────────────────────────────────────────
TEST_F(SnippetRanking, AKanjiLookupIsUnaffected)
{
    const auto ids = rankedIds(*search, kKotoZither); // 琴
    ASSERT_FALSE(ids.empty());
    const std::size_t zither = rankOf(*search, ids, kKotoZither);
    EXPECT_EQ(zither, 0u) << "looking up \xe7\x90\xb4 should answer \xe7\x90\xb4";
}

// ──────────────────────────────────────────────────────────────────────
// A construction on its own is grammar, not a word (field report,
// 2026-09-29): ～てからでなければ and ～ておく taken apart led with て, 手.
// ──────────────────────────────────────────────────────────────────────
TEST_F(SnippetRanking, AConstructionOnItsOwnHasNoWordEntries)
{
    // てからでなければ, ておいて
    for (const char *construction :
         {"\xe3\x81\xa6\xe3\x81\x8b\xe3\x82\x89\xe3\x81\xa7\xe3\x81\xaa\xe3\x81\x91\xe3\x82\x8c\xe3\x81\xb0",
          "\xe3\x81\xa6\xe3\x81\x8a\xe3\x81\x84\xe3\x81\xa6"})
    {
        SCOPED_TRACE(construction);
        const SnippetInfo info = buildSnippetCard(*search, construction, /*includeExamples=*/false);
        EXPECT_TRUE(info.ok);
        EXPECT_TRUE(info.getWords().empty()) << "the card was given word entries for a construction";
    }
    // A construction that IS a dictionary word keeps its entry: でなければ.
    const auto ids = rankedIds(*search, "\xe3\x81\xa7\xe3\x81\xaa\xe3\x81\x91\xe3\x82\x8c\xe3\x81\xb0");
    EXPECT_FALSE(ids.empty());
}

// Spec 034 T016 (FR-007): a word the dictionary lacks is said to be unknown.
// グレズリー has no entry, and グレズ (grease) is a word inside it; the card
// must not answer with the fragment, so the reader sees "No dictionary entry
// found" for the word they pointed at.
TEST_F(SnippetRanking, AnUnknownWordIsSaidToBeUnknown)
{
    // グレズリー
    const char *unknown = "\xe3\x82\xb0\xe3\x83\xac\xe3\x82\xba\xe3\x83\xaa\xe3\x83\xbc";
    const SnippetInfo info = buildSnippetCard(*search, unknown, /*includeExamples=*/false);
    EXPECT_TRUE(info.ok);
    for (const auto &word : info.getWords())
    {
        ADD_FAILURE() << "the card offered entry " << word.getId() << " for a word the dictionary does not have";
    }
}