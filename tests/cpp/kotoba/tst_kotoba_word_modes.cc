/**
 * @file tst_kotoba_word_modes.cc
 * @brief The word-relationship engine against the REAL corpus (spec 021).
 *
 * The pure modules are covered with synthetic pools elsewhere; these tests
 * ask whether real JMdict data survives the engine's half - the exclusion
 * set (research R7), the Antonym pool and lifecycle (US2), and the match
 * log's A ply line (research R10). Skips cleanly without the dictionaries.
 */
#include <nihongo/kotoba_battle.hpp>
#include <dict_search.hpp>
#include "../dict_requirements.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace
{
uint32_t idOf(Search::DictSearch &search, const std::string &surface)
{
    auto ids = search.jmdict->id_by_kanji(surface);
    if (ids.empty())
    {
        ids = search.jmdict->id_by_reading(surface);
    }
    return ids.empty() ? 0u : ids.front();
}

bool has(const std::vector<uint32_t> &set, uint32_t id)
{
    return std::find(set.begin(), set.end(), id) != set.end();
}
} // namespace

/**
 * Research R7: every entry that shares a gloss row with 学校 is in its
 * exclusion set, and 学校 itself is not. Fails without exclusionSetFor.
 */
TEST(KotobaBattle, ExclusionDropsGlossSharers)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    Search::DictSearch search;

    const uint32_t school = idOf(search, "学校");
    ASSERT_NE(school, 0u);
    const auto set = game.exclusionSetFor(school);
    ASSERT_FALSE(set.empty());
    EXPECT_FALSE(has(set, school)) << "an entry is not its own rival";

    std::size_t sharers = 0;
    for (const auto &gloss : search.jmdict->gloss_by_id(school))
    {
        for (const auto id : search.jmdict->id_by_glossary(gloss))
        {
            if (id == school)
            {
                continue;
            }
            ++sharers;
            EXPECT_TRUE(has(set, id)) << "entry " << id << " also means '" << gloss << "' and is not excluded";
        }
    }
    EXPECT_GT(sharers, 0u) << "学校 shares no gloss with anything - the corpus changed shape";
}

/**
 * Research R7: a recorded antonym is never a wrong answer. Data-driven: the
 * first JLPT word carrying an `ant` reference that resolves. Fails without
 * the antonym half of exclusionSetFor.
 */
TEST(KotobaBattle, ExclusionDropsRecordedAntonyms)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt);
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    Search::DictSearch search;

    bool checked = false;
    for (const uint32_t level : {5u, 4u, 3u, 2u, 1u})
    {
        for (const uint32_t wid : search.jlpt->get_words(level))
        {
            const std::string surf = search.jlpt->get_word_by_id(wid);
            const uint32_t id = idOf(search, surf);
            if (id == 0)
            {
                continue;
            }
            const auto refs = search.jmdict->antonyms_by_id(id);
            if (refs.empty())
            {
                continue;
            }
            const uint32_t antonym = idOf(search, refs.front().word);
            if (antonym == 0 || antonym == id)
            {
                continue;
            }
            EXPECT_TRUE(has(game.exclusionSetFor(id), antonym))
                << surf << " records " << refs.front().word << " as its opposite, yet it could be a wrong answer";
            checked = true;
            break;
        }
        if (checked)
        {
            break;
        }
    }
    EXPECT_TRUE(checked) << "no JLPT word carries a resolvable antonym - the corpus changed shape";
}

/**
 * Spec 021 US4: a word's recorded family is excluded from the wrong answers
 * and never contains the word itself. 大きい's family is 大きな / 大様 /
 * 大規模 in the installed corpus. Skips where the corpus has no WordNet -
 * the exclusion still works, it simply has one input fewer.
 */
TEST(KotobaBattle, ExclusionDropsRecordedSynonyms)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict);
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    Search::DictSearch search;

    const uint32_t big = idOf(search, "大きい");
    ASSERT_NE(big, 0u);
    const auto family = game.getSynonymsOf(big);
    if (family.empty())
    {
        GTEST_SKIP() << "no WordNet synonyms in this corpus";
    }
    EXPECT_EQ(std::find(family.begin(), family.end(), "大きい"), family.end()) << "a word is not its own family";

    const auto set = game.exclusionSetFor(big);
    for (const auto &syn : family)
    {
        const uint32_t id = idOf(search, syn);
        if (id == 0 || id == big)
        {
            continue;
        }
        EXPECT_TRUE(has(set, id)) << syn << " is in 大きい's family yet could be offered as a wrong answer";
    }
}

/**
 * Spec 021 US4: the family is a lens on the RESULT, never a hint. While the
 * round is being played getSameFamily() is empty whatever the answer is;
 * after the pick it names the answer's family (or nothing, for a word with
 * no recorded one). Fails without the state gate.
 */
TEST(KotobaBattle, SameFamilyIsResultOnly)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt);
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    game.setJlptFilter("");

    bool started = false;
    for (int attempt = 0; attempt < 8 && !started; ++attempt)
    {
        started = game.startRound(Kotoba::GameMode::HomophoneDuel);
    }
    ASSERT_TRUE(started) << game.getLastError();
    ASSERT_EQ(game.getState(), Kotoba::GameState::Playing);
    EXPECT_TRUE(game.getSameFamily().empty()) << "the family names what the answer means; it cannot show while playing";

    game.submitHomophoneChoice(0);
    ASSERT_NE(game.getState(), Kotoba::GameState::Playing);
    // What it holds now is data-dependent - most words have no synset - so
    // the assertion is about the gate, not about the corpus's coverage.
    const auto after = game.getSameFamily();
    const auto answer = game.getHomophoneChoices()[static_cast<std::size_t>(game.getHomophoneCorrectIndex())];
    EXPECT_EQ(std::find(after.begin(), after.end(), answer), after.end()) << "the answer is not its own family";
    game.returnToMenu();
}

/**
 * US2 end to end on real data: the pool builds, a round deals, the answer
 * is present once, the prompt says which sense is meant, and the match log
 * carries the round's inputs in the `A` line (research R10). Fails without
 * GameMode::Antonym in the engine, or without the ply.
 */
TEST(KotobaBattle, AntonymRoundStartsAndLogsItsInputs)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::JmDict, KaiwaTest::Dict::Jlpt);
    auto &game = Kotoba::KotobaBattle::get();
    ASSERT_TRUE(game.init(nullptr));
    // Every level: the per-level pools are small (21 pairs at N5, 76 at N1,
    // measured 2026-09-05) and this test is about the mechanism.
    game.setJlptFilter("");

    bool started = false;
    for (int attempt = 0; attempt < 8 && !started; ++attempt)
    {
        started = game.startRound(Kotoba::GameMode::Antonym);
    }
    ASSERT_TRUE(started) << game.getLastError();
    ASSERT_TRUE(game.isAntonymMode());

    const std::string prompt = game.getAntonymPrompt();
    EXPECT_FALSE(prompt.empty());
    EXPECT_FALSE(game.getAntonymPromptGloss().empty()) << "the play screen must say which sense is meant";
    const auto choices = game.getAntonymChoices();
    ASSERT_GE(choices.size(), 2u);
    ASSERT_LE(choices.size(), 4u);
    EXPECT_EQ(std::set<std::string>(choices.begin(), choices.end()).size(), choices.size()) << "duplicate choice";
    EXPECT_EQ(std::find(choices.begin(), choices.end(), prompt), choices.end()) << "the prompt is among its rivals";
    const int correct = game.getAntonymCorrectIndex();
    ASSERT_GE(correct, 0);
    ASSERT_LT(correct, static_cast<int>(choices.size()));
    const auto glosses = game.getAntonymChoiceGlosses();
    ASSERT_EQ(glosses.size(), choices.size());
    EXPECT_EQ(glosses[static_cast<std::size_t>(correct)], game.getAntonymGloss());

    // One click decides; the log names the inputs before the outcome.
    const bool won = game.submitAntonymChoice(0);
    EXPECT_EQ(won, correct == 0);
    EXPECT_EQ(game.getAntonymChosenIndex(), 0);
    EXPECT_NE(game.getState(), Kotoba::GameState::Playing);

    const std::string path = game.getMatchLogPath();
    ASSERT_FALSE(path.empty());
    std::ifstream in(path);
    ASSERT_TRUE(in.is_open()) << path;
    std::string offered;
    for (const auto &c : choices)
    {
        offered += offered.empty() ? c : "|" + c;
    }
    const std::string needle = "A " + prompt + " offered=[" + offered + "] pick=0 " + (won ? "ok" : "miss");
    bool found = false;
    for (std::string line; std::getline(in, line);)
    {
        if (line.find(needle) != std::string::npos)
        {
            found = true;
        }
    }
    EXPECT_TRUE(found) << "no ply line '" << needle << "' in " << path;
    game.returnToMenu();
}
