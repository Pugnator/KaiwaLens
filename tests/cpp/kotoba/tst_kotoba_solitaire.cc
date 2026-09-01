/**
 * Kanji Solitaire rules (D21 + D22). Pure logic against a synthetic
 * compound graph — no corpus, no engine. What these pin down is the
 * GAME SHAPE the D22 audit demanded: a goal you can reach or fail
 * (going out vs the stall clock), tiles whose two faces both matter,
 * and the on-ramp that keeps a beginner's chain alive.
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_solitaire.hpp"
#include "nihongo/unicode_convert.hpp"
#include <algorithm>
#include <set>

using namespace Kotoba;
using Solitaire::Match;
using Solitaire::Rules;
using Solitaire::Tile;

namespace
{
std::vector<Jukugo::PoolWord> pool()
{
    return {
        {"大学", "だいがく", "university", "N5"},  {"学生", "がくせい", "student", "N5"},
        {"学校", "がっこう", "school", "N5"},      {"生活", "せいかつ", "life", "N4"},
        {"活動", "かつどう", "activity", "N3"},    {"動物", "どうぶつ", "animal", "N5"},
        {"校長", "こうちょう", "principal", "N2"}, {"人生", "じんせい", "one's life", "N4"},
        {"大人", "おとな", "adult", "N5"},         {"人物", "じんぶつ", "person", "N3"},
        {"物語", "ものがたり", "tale", "N3"},      {"言語", "げんご", "language", "N2"},
        {"学問", "がくもん", "scholarship", "N2"}, {"質問", "しつもん", "question", "N5"},
        {"電車", "でんしゃ", "train", "N5"},       {"電気", "でんき", "electricity", "N5"},
        {"気分", "きぶん", "mood", "N4"},          {"分野", "ぶんや", "field", "N2"},
        {"野生", "やせい", "wild", "N3"},          {"車内", "しゃない", "inside", "N3"},
        {"内容", "ないよう", "content", "N2"},
    };
}

std::map<std::string, Jukugo::KanjiReadings> readings()
{
    return {
        {"大", {{"ダイ", "タイ"}, {"おお"}}},
        {"学", {{"ガク"}, {"まな"}}},
        {"校", {{"コウ"}, {}}},
        {"生", {{"セイ", "ショウ"}, {"い"}}},
        {"活", {{"カツ"}, {}}},
        {"動", {{"ドウ"}, {"うご"}}},
        {"物", {{"ブツ", "モツ"}, {"もの"}}},
        {"長", {{"チョウ"}, {"なが"}}},
        {"人", {{"ジン", "ニン"}, {"ひと"}}},
        {"語", {{"ゴ"}, {"かた"}}},
        {"言", {{"ゲン"}, {"い"}}},
        {"問", {{"モン"}, {"と"}}},
        {"質", {{"シツ"}, {}}},
        {"車", {{"シャ"}, {"くるま"}}},
        {"電", {{"デン"}, {}}},
        {"気", {{"キ", "ケ"}, {}}},
        {"分", {{"ブン", "フン"}, {"わ"}}},
        {"野", {{"ヤ"}, {"の"}}},
        {"内", {{"ナイ"}, {"うち"}}},
        {"容", {{"ヨウ"}, {}}},
    };
}

/// The on-ramp: kanji that are words by themselves.
std::map<std::string, Jukugo::PoolWord> soloWords()
{
    return {
        {"人", {"人", "ひと", "person", "N5"}},
        {"車", {"車", "くるま", "car", "N5"}},
        {"気", {"気", "き", "spirit", "N5"}},
    };
}

Rules makeRules(uint32_t seed = 7)
{
    return Rules(Jukugo::buildGraph(pool()), readings(), soloWords(), seed);
}
} // namespace

TEST(SolitaireDeal, TilesCarryTwoFacesAndNoFaceRepeatsInTheHand)
{
    for (uint32_t seed = 1; seed <= 25; ++seed)
    {
        Rules rules = makeRules(seed);
        Match m;
        ASSERT_TRUE(rules.deal(m)) << "seed " << seed;
        EXPECT_EQ(m.hand.size(), static_cast<std::size_t>(Match::kHandSize));
        EXPECT_FALSE(m.deck.empty());
        std::set<std::string> faces;
        for (const auto &tile : m.hand)
        {
            EXPECT_FALSE(tile.a.empty());
            EXPECT_FALSE(tile.b.empty());
            EXPECT_TRUE(faces.insert(tile.a).second) << "seed " << seed << ": duplicate face";
            EXPECT_TRUE(faces.insert(tile.b).second) << "seed " << seed << ": duplicate face";
        }
        EXPECT_TRUE(rules.hasAnyPlay(m)) << "seed " << seed << " dealt a dead opening";
        EXPECT_EQ(m.swaps, Match::kSwaps);
    }
}

TEST(SolitairePlay, EitherFacePlaysAndTheWholeTileIsSpent)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "\xE5\xAD\xA6";                    // 学
    m.hand = {{"\xE9\x9B\xBB", "\xE7\x94\x9F"}}; // 電|生 — only 生 chains from 学
    m.deck.clear();
    m.swaps = Match::kSwaps;

    const auto result = rules.play(m, 0, 1, Jukugo::Side::Right, discovered); // 学+生
    ASSERT_TRUE(result.valid);
    EXPECT_EQ(result.word.surface, "\xE5\xAD\xA6\xE7\x94\x9F");
    EXPECT_EQ(m.table, "\xE7\x94\x9F") << "the played face becomes the table";
    // The whole tile is gone — 電 went with it. That is the domino cost.
    EXPECT_TRUE(m.over) << "hand empty with an empty deck: went out";
    EXPECT_TRUE(m.won);
    EXPECT_NE(m.outcome.find("went out"), std::string::npos);
}

TEST(SolitairePlay, ASoloWordMovesTheChainForHalfTheValue)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "\xE6\xB4\xBB"; // 活 — 車 has no compound with it in this pool
    m.hand = {{"\xE8\xBB\x8A", "\xE9\x9B\xBB"}, {"\xE5\x86\x85", "\xE5\xAE\xB9"}}; // 車|電, 内|容
    m.deck.clear();
    m.swaps = Match::kSwaps;
    ASSERT_FALSE(rules.hasCompound(m));
    ASSERT_TRUE(rules.hasAnyPlay(m)) << "車 is a word by itself - the on-ramp";

    const auto result = rules.playSolo(m, 0, 0, discovered); // play 車 alone
    ASSERT_TRUE(result.valid);
    EXPECT_EQ(result.word.surface, "\xE8\xBB\x8A");
    EXPECT_EQ(result.word.reading, "くるま");
    EXPECT_EQ(m.table, "\xE8\xBB\x8A") << "a solo play still moves the chain";
    EXPECT_EQ(m.soloPlays, 1);
    // N5 base is 10; solo halves it; ×1.2 confidence; NEW ×1.5 → 9.
    EXPECT_EQ(result.word.points, 9);
    // 車内 is now live: the on-ramp opened a compound.
    EXPECT_TRUE(rules.hasCompound(m));
}

TEST(SolitairePlay, SoloRefusedForAKanjiThatIsNotAWord)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "\xE5\xAD\xA6";
    m.hand = {{"\xE9\x9B\xBB", "\xE6\xB4\xBB"}}; // 電|活 — neither is a solo word here
    const auto result = rules.playSolo(m, 0, 0, discovered);
    EXPECT_FALSE(result.valid);
    EXPECT_TRUE(m.chain.empty());
}

TEST(SolitaireDefense, AWrongPairOpensTheSameQuizAndIsNeverChargedTwice)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "\xE5\xAD\xA6";                    // 学
    m.hand = {{"\xE8\xBB\x8A", "\xE9\x9B\xBB"}}; // 車|電 — 学車 is not a word
    m.swaps = Match::kSwaps;

    const auto attempt = rules.play(m, 0, 0, Jukugo::Side::Right, discovered); // 学+車?
    ASSERT_TRUE(attempt.defenseOpened);
    ASSERT_TRUE(m.defense.has_value());
    // The card wears one script and only on'yomi defends (D19/D19a).
    int rightReal = -1;
    for (std::size_t i = 0; i < m.defense->rightOptions.size(); ++i)
    {
        if (m.defense->rightReal[i])
        {
            EXPECT_EQ(m.defense->rightOptions[i], "シャ");
            rightReal = static_cast<int>(i);
        }
    }
    ASSERT_NE(rightReal, -1);
    int leftReal = -1;
    for (std::size_t i = 0; i < m.defense->leftReal.size(); ++i)
    {
        if (m.defense->leftReal[i])
        {
            leftReal = static_cast<int>(i);
        }
    }
    ASSERT_NE(leftReal, -1);
    EXPECT_TRUE(rules.defend(m, leftReal, rightReal)) << "both real picks defend";
    EXPECT_EQ(m.verdict, Jukugo::Match::DefenseVerdict::Defended);

    const auto again = rules.play(m, 0, 0, Jukugo::Side::Right, discovered);
    EXPECT_TRUE(again.repeated) << "an answered question is never charged twice";
}

TEST(SolitaireExchange, ASwapDrawsTowardACompoundAndAPassOnlyTicksTheClock)
{
    Rules rules = makeRules();
    Match m;
    m.table = "\xE5\xAD\xA6";                    // 学
    m.hand = {{"\xE9\x9B\xBB", "\xE6\xB4\xBB"}}; // 電|活 dead vs 学
    m.deck = {{"\xE7\x94\x9F", "\xE6\xB0\x97"}}; // 生|気 — 生 unlocks 学生
    m.swaps = 1;
    ASSERT_FALSE(rules.hasCompound(m));

    rules.exchange(m, 0);
    EXPECT_EQ(m.swaps, 0);
    EXPECT_TRUE(rules.hasCompound(m)) << "the swap must cycle to a playable tile";
    EXPECT_EQ(m.passes, 1) << "an exchange is a wordless turn";

    // No swaps left: exchanging is a bare pass — the clock and nothing else.
    const auto handBefore = m.hand;
    for (int i = 1; i < Match::kStallLimit && !m.over; ++i)
    {
        rules.exchange(m, 0);
    }
    EXPECT_TRUE(m.over) << "the stall clock must end the match";
    EXPECT_FALSE(m.won);
    EXPECT_NE(m.outcome.find("chain died"), std::string::npos) << "a loss must read as a loss (D22)";
    EXPECT_EQ(m.hand[0].a, handBefore[0].a) << "a bare pass moves nothing";
}

TEST(SolitaireWin, GoingOutIsTheGoalAndItIsReachable)
{
    // 学 → 学生(spends 生|X) → 生活(spends 活|Y) → hand empty on a dry deck.
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "\xE5\xAD\xA6";
    m.hand = {{"\xE7\x94\x9F", "\xE9\x9B\xBB"}, {"\xE6\xB4\xBB", "\xE5\xAE\xB9"}};
    m.deck.clear();
    m.swaps = Match::kSwaps;

    ASSERT_TRUE(rules.play(m, 0, 0, Jukugo::Side::Right, discovered).valid); // 学生
    ASSERT_FALSE(m.over);
    ASSERT_TRUE(rules.play(m, 0, 0, Jukugo::Side::Right, discovered).valid); // 生活
    EXPECT_TRUE(m.over);
    EXPECT_TRUE(m.won);
    EXPECT_EQ(m.chain.size(), 2u);
}

TEST(SolitaireHint, ACompoundOutranksTheOnRampAndTheHintCostsOnce)
{
    Rules rules = makeRules();
    Match m;
    m.table = "\xE5\xAD\xA6";
    m.hand = {{"\xE8\xBB\x8A", "\xE7\x94\x9F"}}; // 車|生: solo 車 exists, but 学生 is the better hint
    m.swaps = Match::kSwaps;

    ASSERT_TRUE(rules.hint(m));
    EXPECT_FALSE(m.hintSolo) << "a compound hint outranks the on-ramp";
    EXPECT_EQ(m.hintTile, 0);
    EXPECT_EQ(m.hintFace, 1);
    EXPECT_TRUE(m.nextRewardHalved);

    // With only a solo available, the honest hint is the on-ramp.
    Match m2;
    m2.table = "\xE6\xB4\xBB";
    m2.hand = {{"\xE8\xBB\x8A", "\xE9\x9B\xBB"}};
    m2.swaps = Match::kSwaps;
    ASSERT_TRUE(rules.hint(m2));
    EXPECT_TRUE(m2.hintSolo);
}
