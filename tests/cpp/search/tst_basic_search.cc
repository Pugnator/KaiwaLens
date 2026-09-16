#include "gtest/gtest.h"
#include "kaiwalens.hpp"
#include "nihongo/unidic_search.hpp"
#include "../dict_requirements.hpp"

namespace
{
class DictSearchTest : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        // Declare the data we need; never rebuild the user's corpus (#288).
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Kanji, KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt,
                                 KaiwaTest::Dict::Tatoeba, KaiwaTest::Dict::UniDic);
        search = std::make_unique<Search::DictSearch>();
    }

    Search::DictSearch::Ptr search;
};

TEST_F(DictSearchTest, SearchKanji)
{
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->kanjidict->all_ids().empty());
    EXPECT_FALSE(search->kanjidict->ids_by_grade(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_stroke_number(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_jlpt(1).empty());
    EXPECT_FALSE(search->kanjidict->ids_by_freq(1).empty());

    EXPECT_FALSE(search->kanjidict->ids_in_string("人").empty());
    EXPECT_TRUE(search->kanjidict->ids_in_string("not a kanji").empty());
    EXPECT_FALSE(search->kanjidict->ids_in_string("漢字").empty());
    EXPECT_FALSE(search->kanjidict->ids_in_string("カタカナ人").empty());
    EXPECT_TRUE(search->kanjidict->ids_in_string("123ABC").empty());

    uint32_t id = search->kanjidict->id_by_literal(U'人');
    EXPECT_NE(id, 0);
    EXPECT_EQ(id, search->kanjidict->id_by_literal("人"));
    uint32_t code_point = search->kanjidict->code_point_by_id(id);
    EXPECT_EQ(search->kanjidict->id_by_code_point(code_point), id);
    EXPECT_EQ(code_point, U'人');
    EXPECT_EQ(search->kanjidict->stroke_number_by_id(id), 2);
    EXPECT_EQ(search->kanjidict->literal_by_id(id), "人");
    EXPECT_GT(search->kanjidict->jlpt_by_id(id), 0);
    EXPECT_FALSE(search->kanjidict->kun_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->on_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->meaning_by_id(id).empty());
    EXPECT_FALSE(search->kanjidict->nanori_by_id(id).empty());
}

TEST_F(DictSearchTest, JmdictPriorityRanksHomographs)
{
    ASSERT_NE(search, nullptr);
    // The homograph bug the word card showed (#337 follow-up): hovering
    // とき led with 斎 (an obscure Buddhist meal, no priority tags) over
    // 時 (ichi1/news1/nf04) because entry id was the only tiebreak. The
    // priority score is JMdict's own frequency data; 時 must dominate.
    // Resolved through the reading rather than pinned entry ids, so the
    // test survives JMdict releases.
    uint32_t timeScore = 0;
    uint32_t mealScore = 0;
    bool sawMealEntry = false;
    for (const uint32_t id : search->jmdict->id_by_reading("とき"))
    {
        const auto kanji = search->jmdict->kanji_by_id(id);
        if (std::find(kanji.begin(), kanji.end(), "時") != kanji.end())
        {
            timeScore = search->jmdict->priority_score_by_id(id, "とき");
        }
        if (std::find(kanji.begin(), kanji.end(), "斎") != kanji.end())
        {
            sawMealEntry = true;
            mealScore = search->jmdict->priority_score_by_id(id, "とき");
        }
    }
    EXPECT_GT(timeScore, 0u) << "時 carries ichi1/news1 tags; a zero means the priority columns went missing";
    EXPECT_TRUE(sawMealEntry);
    EXPECT_GT(timeScore, mealScore);

    // The written-form term: 時 scored as its common reading beats 時
    // scored as a spelling the tags do not cover.
    const auto timeIds = search->jmdict->id_by_kanji("時");
    ASSERT_FALSE(timeIds.empty());
    EXPECT_GE(search->jmdict->priority_score_by_id(timeIds.front(), "時"),
              search->jmdict->priority_score_by_id(timeIds.front(), "zzz"));
}

TEST_F(DictSearchTest, SearchJmDict)
{
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->jmdict->id_by_kanji("食べる").empty());
    EXPECT_TRUE(search->jmdict->id_by_kanji("絶対存在しない").empty());
    EXPECT_FALSE(search->jmdict->id_by_reading("たべる").empty());
    EXPECT_FALSE(search->jmdict->id_by_glossary("to eat").empty());
    EXPECT_TRUE(search->jmdict->id_by_glossary("nonexistentword").empty());
    EXPECT_FALSE(search->jmdict->id_by_fieldOfApplication("computing").empty());
    EXPECT_FALSE(search->jmdict->id_by_pos("unclassified").empty());
    EXPECT_FALSE(search->jmdict->id_by_relevantInfo("obsolete term").empty());
    EXPECT_FALSE(search->jmdict->id_by_dialect("Kansai-ben").empty());
}

TEST_F(DictSearchTest, SearchJLPTVoiced)
{
    // Its own test because it needs the audio table, which the game corpus
    // does not carry (see the note on DictSearchTest.SearchTatoebaVoiced).
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::TatoebaAudio);
    EXPECT_FALSE(search->jlpt->get_voiced_words(1).empty());
    EXPECT_TRUE(search->jlpt->get_voiced_words(99999).empty());
}

TEST_F(DictSearchTest, SearchJLPT)
{
    EXPECT_FALSE(search->jlpt->get_words(1).empty());
    EXPECT_TRUE(search->jlpt->get_words(99999).empty());

    uint32_t sample_id = 1;
    std::string word = search->jlpt->get_word_by_id(sample_id);
    EXPECT_FALSE(word.empty());
    EXPECT_TRUE(search->jlpt->get_word_by_id(999999).empty());

    std::string test_word = "食べる";
    uint32_t id = search->jlpt->get_id_by_word(test_word);
    EXPECT_NE(id, 0);
    EXPECT_EQ(search->jlpt->get_id_by_word("notaword"), 0);

    if (id != 0)
    {
        EXPECT_EQ(search->jlpt->get_word_by_id(id), test_word);
    }
}

TEST_F(DictSearchTest, SearchVG)
{
    ASSERT_NE(search, nullptr);
}

TEST_F(DictSearchTest, SearchTatoeba)
{
    ASSERT_NE(search, nullptr);
    EXPECT_FALSE(search->example->examples_for_plain_form("為る").empty());
    EXPECT_TRUE(search->example->examples_for_plain_form("nonexistentword").empty());
    EXPECT_FALSE(search->example->examples_for_reading("する").empty());
    EXPECT_TRUE(search->example->examples_for_reading("nonexistentword").empty());
    EXPECT_FALSE(search->example->examples_for_inflected_form("した").empty());
    EXPECT_TRUE(search->example->examples_for_inflected_form("nonexistentword").empty());
    constexpr uint32_t kSampleTatoebaIdWithAudio = 77409;
    EXPECT_FALSE(search->example->tatoeba_example(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_example(999999).empty());
    EXPECT_FALSE(search->example->tatoeba_translation_eng(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_translation_eng(999999).empty());
    EXPECT_FALSE(search->example->tatoeba_translation_rus(kSampleTatoebaIdWithAudio).empty());
    EXPECT_TRUE(search->example->tatoeba_translation_rus(999999).empty());
}

TEST_F(DictSearchTest, SearchTatoebaVoiced)
{
    // Everything here reads TatoebaAudio, and the GAME corpus does not ship
    // that table - a word game needs no pronunciation. Without this guard the
    // queries throw "no such table: TatoebaAudio", the calls return empty, and
    // four assertions fail on a corpus that is simply a different shape.
    //
    // The requirement already existed; this fixture just never declared it.
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::TatoebaAudio);

    EXPECT_FALSE(search->example->voiced_examples_for_plain_form("為る").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_plain_form("nonexistentword").empty());
    EXPECT_FALSE(search->example->voiced_examples_for_reading("する").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_reading("nonexistentword").empty());
    EXPECT_FALSE(search->example->voiced_examples_for_inflected_form("した").empty());
    EXPECT_TRUE(search->example->voiced_examples_for_inflected_form("nonexistentword").empty());
}

TEST_F(DictSearchTest, SearchUniDicBySurface)
{
    ASSERT_NE(search, nullptr);
    ASSERT_NE(search->unidict, nullptr);

    const std::string surface_word = "食べろ"; // ichidan imperative form
    auto ids = search->unidict->id_by_surface(surface_word);
    EXPECT_FALSE(ids.empty());

    const uint32_t id = ids.front();
    EXPECT_EQ(search->unidict->surface_by_id(id), surface_word);
    EXPECT_EQ(search->unidict->lemma_by_id(id), "食べる");
    EXPECT_EQ(search->unidict->lemma_reading_by_id(id), "タベル");

    auto entry = search->unidict->get_entry(id);
    EXPECT_TRUE(entry.found);
    EXPECT_EQ(entry.surface, surface_word);
    EXPECT_EQ(entry.lemma, "食べる");
    EXPECT_EQ(search->unidict->conjugation_form_by_id(id), entry.conjugation_form);
    EXPECT_EQ(search->unidict->pos1_by_id(id), entry.pos1);
    EXPECT_FALSE(entry.conjugation_type.empty());
    EXPECT_FALSE(entry.pos1.empty());
    EXPECT_FALSE(entry.conjugation_form.empty());
}

TEST_F(DictSearchTest, SearchUniDicByLemma)
{
    ASSERT_NE(search, nullptr);
    ASSERT_NE(search->unidict, nullptr);

    const std::string lemma_word = "行く";
    auto ids = search->unidict->id_by_lemma(lemma_word);
    EXPECT_FALSE(ids.empty());

    bool foundMatchingLemma = false;
    Search::UniDicEntry entry{};

    for (auto candidateId : ids)
    {
        auto lemma = search->unidict->lemma_by_id(candidateId);
        if (lemma == lemma_word)
        {
            entry = search->unidict->get_entry(candidateId);
            foundMatchingLemma = entry.found;
            break;
        }
    }

    EXPECT_TRUE(foundMatchingLemma);
    EXPECT_EQ(entry.lemma, lemma_word);
    EXPECT_FALSE(entry.surface.empty());
    EXPECT_FALSE(entry.pos1.empty());
    EXPECT_FALSE(entry.conjugation_type.empty());
    EXPECT_FALSE(entry.conjugation_form.empty());
}

TEST_F(DictSearchTest, SearchUniDicLookupFirst)
{
    ASSERT_NE(search, nullptr);
    ASSERT_NE(search->unidict, nullptr);

    const std::string word = "した"; // irregular form of する
    auto entry = search->unidict->lookup_first(word);
    EXPECT_TRUE(entry.found);
    EXPECT_EQ(entry.surface, word);
    EXPECT_FALSE(entry.lemma.empty());
    EXPECT_FALSE(entry.pos1.empty());
    EXPECT_FALSE(entry.conjugation_type.empty());
    EXPECT_FALSE(entry.lemma_reading.empty());

    auto ids = search->unidict->lookup(word);
    EXPECT_FALSE(ids.empty());
    bool hasLemma = false;
    for (auto candidateId : ids)
    {
        if (!search->unidict->lemma_by_id(candidateId).empty())
        {
            hasLemma = true;
            break;
        }
    }
    EXPECT_TRUE(hasLemma);
}

// ── JmdictSearch::search(SearchRequest) ─────────────────────────────────
//
// The user-facing dictionary search, and until now the only search path with
// no test at all. It picks its SQL operator per query: `=` for a plain word,
// so the index is reachable, and LIKE when the query carries a wildcard,
// because an index cannot answer one. See docs/PERF-ANALYSIS.md.

TEST_F(DictSearchTest, SearchByReadingFindsTheWord)
{
    Search::SearchRequest request("\xe3\x81\xad\xe3\x81\x93"); // ねこ
    request.enableSearchInReading();
    EXPECT_FALSE(search->jmdict->search(std::make_unique<Search::SearchRequest>(request)).empty());
}

TEST_F(DictSearchTest, SearchByKanjiFindsTheWord)
{
    Search::SearchRequest request("\xe7\x8c\xab"); // 猫
    request.enableSearchInWriting();
    EXPECT_FALSE(search->jmdict->search(std::make_unique<Search::SearchRequest>(request)).empty());
}

TEST_F(DictSearchTest, SearchByGlossFindsTheWord)
{
    Search::SearchRequest request("cat");
    request.enableSearchInGlossary();
    EXPECT_FALSE(search->jmdict->search(std::make_unique<Search::SearchRequest>(request)).empty());
}

TEST_F(DictSearchTest, GlossSearchIsCaseSensitive)
{
    // Requested deliberately (2026-09-13). The corpus makes the case for it
    // better than any argument could: "polish" has 8 glosses and "Polish" 1,
    // "march" has 6 and "March" 2, "cat" has 7 and "CAT" - the abbreviation -
    // has 1. LIKE folded ASCII case and ran them together; `=` does not.
    const auto glossHits = [this](const char *needle)
    {
        Search::SearchRequest request(needle);
        request.enableSearchInGlossary();
        return search->jmdict->search(std::make_unique<Search::SearchRequest>(request));
    };

    const auto lower = glossHits("polish");
    const auto upper = glossHits("Polish");
    ASSERT_FALSE(lower.empty()) << "the lowercase word is missing from this corpus";
    ASSERT_FALSE(upper.empty()) << "the capitalised word is missing from this corpus";

    // The property: they are not the same answer. Under LIKE they were.
    EXPECT_NE(lower, upper) << "gloss search folded case; it is meant to be exact";

    // And a capitalisation the corpus does not carry finds nothing, rather
    // than quietly falling back to the lowercase entry.
    EXPECT_TRUE(glossHits("Cat").empty()) << "a spelling that is not in the dictionary matched anyway";
}

TEST_F(DictSearchTest, AWildcardStillSearchesAsAWildcard)
{
    // The feature a blanket `=` would have removed. SearchRequest turns a typed
    // `*` into `%`, so this must still reach LIKE and still match a prefix.
    Search::SearchRequest wild("\xe3\x81\xad\xe3\x81\x93*"); // ねこ*
    wild.enableSearchInReading();
    const auto hits = search->jmdict->search(std::make_unique<Search::SearchRequest>(wild));
    EXPECT_FALSE(hits.empty()) << "a trailing * no longer matches anything";
}

TEST_F(DictSearchTest, AWildcardMatchesMoreThanTheExactWord)
{
    // Stated as the property rather than a count: the wildcard form must be a
    // superset of the exact one, which is what proves LIKE is still running
    // rather than the `*` being matched literally.
    Search::SearchRequest exact("\xe3\x81\xad\xe3\x81\x93"); // ねこ
    exact.enableSearchInReading();
    const auto exactHits = search->jmdict->search(std::make_unique<Search::SearchRequest>(exact));

    Search::SearchRequest wild("\xe3\x81\xad\xe3\x81\x93*"); // ねこ*
    wild.enableSearchInReading();
    const auto wildHits = search->jmdict->search(std::make_unique<Search::SearchRequest>(wild));

    ASSERT_FALSE(exactHits.empty());
    EXPECT_GE(wildHits.size(), exactHits.size()) << "the wildcard matched fewer words than the exact query";
}

TEST_F(DictSearchTest, AMissingWordFindsNothing)
{
    Search::SearchRequest request("notajapanesewordatall");
    request.enableSearchInReading().enableSearchInWriting().enableSearchInGlossary();
    EXPECT_TRUE(search->jmdict->search(std::make_unique<Search::SearchRequest>(request)).empty());
}

// ── Which entry a surface resolves to ───────────────────────────────────
//
// A surface can belong to several entries and every caller takes the first.
// Rowid order made that the OLDEST entry rather than the likeliest word, and
// 彼 came back as あれ - "that; down there..." - instead of かれ, "he"
// (field report, 2026-09-13).

TEST_F(DictSearchTest, AHomographResolvesToTheLikeliestEntry)
{
    // 彼 is three entries: あれ (1000580), かれ (1483070), かの (2845746).
    // JMdict marks the あれ entry's 彼 form "rarely used kanji form" and gives
    // it no priority; かれ carries ichi1. That is the ranking signal.
    const auto ids = search->jmdict->id_by_kanji("\xe5\xbd\xbc"); // 彼
    ASSERT_GE(ids.size(), 2u) << "this corpus has only one 彼 entry; the test proves nothing";

    const auto glosses = search->jmdict->gloss_by_id(ids.front());
    ASSERT_FALSE(glosses.empty());
    EXPECT_NE(glosses.front().find("he"), std::string::npos)
        << "彼 resolved to an entry glossed '" << glosses.front() << "'";
}

TEST_F(DictSearchTest, RankingReordersRatherThanDiscards)
{
    // Every entry is still returned - only the order changed. Dropping one
    // would break the relationship games, which resolve references by surface
    // and need all of them.
    const auto ids = search->jmdict->id_by_kanji("\xe5\xbd\xbc");
    std::set<uint32_t> unique(ids.begin(), ids.end());
    EXPECT_EQ(unique.size(), ids.size()) << "duplicate entry ids";
    EXPECT_GE(ids.size(), 2u);
}

// ── Sense-aware helpers ─────────────────────────────────────────────────

TEST_F(DictSearchTest, GlossBySenseReturnsOneSenseNotOneGloss)
{
    // 猫 sense 1 carries TWO glosses - "cat (esp. the domestic cat, Felis
    // catus)" and "feline" - which is exactly why a sense cannot be recovered
    // by indexing gloss_by_id() with a sense number.
    const auto ids = search->jmdict->id_by_kanji("\xe7\x8c\xab"); // 猫
    ASSERT_FALSE(ids.empty());

    if (!search->jmdict->corpusHasSenseNumbers())
    {
        GTEST_SKIP() << "corpus predates sense numbers; rebuild the dictionaries";
    }

    const auto sense1 = search->jmdict->gloss_by_sense(ids.front(), 1);
    ASSERT_FALSE(sense1.empty());
    EXPECT_NE(sense1.front().find("cat"), std::string::npos) << "sense 1 of 猫 is '" << sense1.front() << "'";

    // A sense number nobody has yields nothing rather than falling back.
    EXPECT_TRUE(search->jmdict->gloss_by_sense(ids.front(), 999).empty());
}

TEST_F(DictSearchTest, TheSlangSenseOfNekoIsHidden)
{
    // The reported case, end to end. 猫's sense 6 is tagged `slang`, which the
    // default hide list covers, so it must not be among the glosses shown -
    // while "cat" must still be.
    if (!search->jmdict->corpusHasSenseNumbers())
    {
        GTEST_SKIP() << "corpus predates sense numbers; rebuild the dictionaries";
    }
    const auto ids = search->jmdict->id_by_kanji("\xe7\x8c\xab");
    ASSERT_FALSE(ids.empty());

    const auto glosses = search->jmdict->gloss_by_id(ids.front());
    ASSERT_FALSE(glosses.empty());
    EXPECT_NE(glosses.front().find("cat"), std::string::npos);

    for (const auto &gloss : glosses)
    {
        EXPECT_EQ(gloss.find("submissive partner"), std::string::npos)
            << "the slang sense reached the caller: '" << gloss << "'";
    }
}

TEST_F(DictSearchTest, AnOrdinaryWordIsNotEntirelyHidden)
{
    // allSensesHidden decides whether a game may use a word at all, so a false
    // positive would silently delete vocabulary from every mode.
    const auto ids = search->jmdict->id_by_kanji("\xe7\x8c\xab"); // 猫
    ASSERT_FALSE(ids.empty());
    EXPECT_FALSE(search->jmdict->allSensesHidden(ids.front())) << "猫 has a plain 'cat' sense and must survive";
}

} // namespace
