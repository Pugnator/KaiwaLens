/**
 * Jukugo Dominoes rules (PC prototype). Pure logic against a synthetic
 * compound graph — no corpus, no engine. What these tests pin down is the
 * ECONOMY the design demands: valid play chains and scores, invalid play
 * opens a defendable risk event instead of a scolding, and brute force is
 * never free (docs/jukugo_dominoes_current_game_design.md §12–§16).
 */
#include <gtest/gtest.h>

#include "nihongo/kotoba_jukugo.hpp"
#include "nihongo/unicode_convert.hpp"
#include "nihongo/kotoba_match_log.hpp"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <random>

using namespace Kotoba::Jukugo;

namespace
{
std::vector<PoolWord> smallPool()
{
    return {
        {"大学", "だいがく", "university", "N5"},
        {"学生", "がくせい", "student", "N5"},
        {"学校", "がっこう", "school", "N5"},
        {"生活", "せいかつ", "life", "N4"},
        {"活動", "かつどう", "activity", "N3"},
        {"動物", "どうぶつ", "animal", "N5"},
        {"校長", "こうちょう", "principal", "N2"},
        {"生涯", "しょうがい", "lifetime", "N1"},
        {"人生", "じんせい", "one's life", "N4"},
        {"大人", "おとな", "adult", "N5"},
        {"人物", "じんぶつ", "person", "N3"},
        {"物語", "ものがたり", "tale", "N3"},
        {"言語", "げんご", "language", "N2"},
        {"学問", "がくもん", "scholarship", "N2"},
        {"質問", "しつもん", "question", "N5"},
        {"電車", "でんしゃ", "train", "N5"},
        {"電気", "でんき", "electricity", "N5"},
        {"気分", "きぶん", "mood", "N4"},
        {"分野", "ぶんや", "field", "N2"},
        {"野生", "やせい", "wild", "N3"},
        {"車内", "しゃない", "inside the car", "N3"},
        {"内容", "ないよう", "content", "N2"},
    };
}

std::map<std::string, KanjiReadings> smallReadings()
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
        {"涯", {{"ガイ"}, {}}},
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

Rules makeRules(uint32_t seed = 7)
{
    return Rules(buildGraph(smallPool()), smallReadings(), seed);
}
} // namespace

TEST(JukugoGraph, DirectionMattersAndDegreeCountsBothSides)
{
    const Graph g = buildGraph(smallPool());
    ASSERT_NE(g.find("大", "学"), nullptr);
    EXPECT_EQ(g.find("大", "学")->surface, "大学");
    EXPECT_EQ(g.find("学", "大"), nullptr) << "学大 is not a word; direction is part of the move";
    // 学: out 学生+学校+学問, in 大学 → degree 4.
    EXPECT_EQ(g.degree("学"), 4);
}

TEST(JukugoGraph, OnlyTwoKanjiWordsBecomeEdges)
{
    auto pool = smallPool();
    pool.push_back({"日本語", "にほんご", "Japanese", "N5"}); // three kanji
    pool.push_back({"お茶", "おちゃ", "tea", "N5"});          // kana + kanji
    const Graph g = buildGraph(pool);
    EXPECT_EQ(g.find("日本", "語"), nullptr);
    EXPECT_EQ(g.degree("茶"), 0);
}

TEST(JukugoDeal, HandsAlwaysOpenWithAtLeastOneLegalMove)
{
    for (uint32_t seed = 1; seed <= 25; ++seed)
    {
        Rules rules = makeRules(seed);
        Match m;
        ASSERT_TRUE(rules.deal(m)) << "seed " << seed;
        // The measured hand size (tools/jukugo_hand_size_sim.py): 4.
        EXPECT_EQ(m.hand.size(), static_cast<std::size_t>(Match::kHandSize));
        EXPECT_EQ(m.cpuHand.size(), static_cast<std::size_t>(Match::kHandSize));
        EXPECT_FALSE(m.deck.empty()) << "the recycling pool must exist";
        EXPECT_TRUE(rules.playerHasMove(m)) << "seed " << seed << " dealt a dead opening hand";
    }
}

/**
 * The field redesign: drawing became EXCHANGING into a recycling pool,
 * with the classic dominoes rule - draw until the hand can play, bounded
 * by one pool cycle. The simulation showed the within-turn loop is what
 * halves stalls; this pins it.
 */
TEST(JukugoExchange, DrawsUntilTheHandCanPlay)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車", "質"};
    m.cpuHand = {"活"};
    m.deck = {"涯", "生"}; // 生 unlocks 学生; the loop must reach it
    m.air = Match::kAir;
    ASSERT_FALSE(rules.playerHasMove(m));

    rules.exchange(m, 0, discovered);
    EXPECT_TRUE(rules.playerHasMove(m)) << "one exchange turn must cycle to a playable card";
    EXPECT_EQ(m.hand.size(), 2u) << "the hand never grows";
    EXPECT_EQ(m.deck.size(), 2u) << "the pool never shrinks";
    EXPECT_GE(m.passes, 1) << "an exchange is a wordless turn";
    EXPECT_EQ(m.air, Match::kAir - 1) << "an exchange spends air";
}

TEST(JukugoExchange, AStalledMatchEndsOnScore)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "涯"; // nothing continues from 涯 in this pool
    m.hand = {"車"};
    m.cpuHand = {"質"};
    m.deck = {"言"}; // equally dead against 涯
    m.air = Match::kAir;
    m.score = 5;
    m.cpuScore = 3;
    for (int i = 0; i < Match::kStallLimit && !m.over; ++i)
    {
        rules.exchange(m, 0, discovered);
    }
    EXPECT_TRUE(m.over) << "wordless turns must end the match, or it never ends";
    EXPECT_TRUE(m.playerWon) << "score decides a dried-up board";
}

/// The companion case, and the one that was missing: the pool itself has run
/// dry. AStalledMatchEndsOnScore above leaves cards in the deck, so it takes
/// the swap path; with deck empty there is nothing to swap with, and the
/// turn used to evaporate instead of counting.
///
/// Without the fix in `exchange` this loops forever in the engine and this
/// test hangs at `!m.over` — which is exactly what the bridge test saw,
/// 1800 identical turns until its bound stopped it.
TEST(JukugoExchange, AnExhaustedPoolStillCostsTheTurn)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "涯";  // nothing continues from 涯 in this pool
    m.hand = {"車"}; // and 車 does not rescue it
    m.cpuHand = {"質"};
    m.deck = {};         // the pool has been played out
    m.air = Match::kAir; // air remains: there is simply nothing to spend it on
    m.score = 5;
    m.cpuScore = 3;
    for (int i = 0; i < Match::kStallLimit * 4 && !m.over; ++i)
    {
        rules.exchange(m, 0, discovered);
    }
    EXPECT_TRUE(m.over) << "a player who cannot move and cannot swap is stuck, "
                           "and being stuck must still spend the turn";
    EXPECT_TRUE(m.playerWon) << "score decides, as it does for any dried-up board";
    EXPECT_EQ(m.air, Match::kAir) << "no air is spent on a swap that cannot happen";
}

TEST(JukugoDeal, TheChainOracleFindsTheFullPlayout)
{
    Rules rules = makeRules();
    std::vector<std::string> words;
    // 学 → 学生 → 生活 → 活動: all three cards playable in one order.
    EXPECT_EQ(rules.longestChain("学", {"生", "活", "動"}, &words), 3);
    EXPECT_EQ(words, (std::vector<std::string>{"学生", "生活", "活動"}));
    EXPECT_EQ(rules.longestChain("学", {"車"}), 0);
}

/**
 * Field feedback: "10 cards and only one possible combination" is not a
 * game. The deal must certify PLAYABILITY — a plan in which the whole
 * hand (or the best achievable part of it, in sparse pools) chains out —
 * and the plan it publishes must be a real, walkable chain.
 */
TEST(JukugoDeal, EveryDealCarriesAWalkablePlan)
{
    for (uint32_t seed = 1; seed <= 25; ++seed)
    {
        Rules rules = makeRules(seed);
        Match m;
        ASSERT_TRUE(rules.deal(m)) << "seed " << seed;
        ASSERT_FALSE(m.plannedChain.empty()) << "seed " << seed;
        // The tiny test pool cannot always chain deep; what the deal OWES
        // is that its published plan is the best this hand can do — the
        // richness bar itself is set by the real corpus, not this pool.
        EXPECT_EQ(static_cast<int>(m.plannedChain.size()), rules.longestChain(m.table, m.hand))
            << "seed " << seed << ": the deal kept a worse plan than the hand allows";

        // Walk the plan: each word must contain the current table kanji,
        // hand the table to its other half, and spend a distinct hand card.
        std::u32string table = UnicodeConvert::detail::utf8ToUtf32(m.table);
        std::multiset<std::string> remaining(m.hand.begin(), m.hand.end());
        for (const auto &surface : m.plannedChain)
        {
            const std::u32string cps = UnicodeConvert::detail::utf8ToUtf32(surface);
            ASSERT_EQ(cps.size(), 2u) << surface;
            ASSERT_TRUE(cps[0] == table[0] || cps[1] == table[0])
                << "seed " << seed << ": " << surface << " does not touch the table";
            const char32_t played = cps[0] == table[0] ? cps[1] : cps[0];
            const std::string card = UnicodeConvert::detail::utf32ToUtf8(std::u32string(1, played));
            const auto held = remaining.find(card);
            ASSERT_NE(held, remaining.end()) << "seed " << seed << ": plan spends " << card << " it does not hold";
            remaining.erase(held);
            table = std::u32string(1, played);
        }
    }
}

TEST(JukugoDebug, ThePossibilityTreeShowsContinuationsAndAdmitsDeadEnds)
{
    Rules rules = makeRules();
    Match live;
    live.table = "学";
    live.hand = {"生", "活"};
    const auto tree = rules.possibilityTree(live);
    ASSERT_FALSE(tree.empty());
    EXPECT_NE(tree[0].find("学生"), std::string::npos) << tree[0];
    // The second level is indented and reuses only unplayed cards.
    bool sawDeeper = false;
    for (const auto &line : tree)
    {
        if (line.rfind("  ", 0) == 0 && line.find("生活") != std::string::npos)
        {
            sawDeeper = true;
        }
    }
    EXPECT_TRUE(sawDeeper);

    Match dead;
    dead.table = "涯";
    dead.hand = {"車"};
    EXPECT_TRUE(rules.possibilityTree(dead).empty());
}

TEST(JukugoPlay, AValidWordChainsScoresAndHandsTheTurnToTheCpu)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"生", "車"};
    m.cpuHand = {"活"}; // 生活 becomes legal the moment 生 hits the table

    const MoveResult r = rules.play(m, 0, Side::Right, discovered); // 学+生
    ASSERT_TRUE(r.valid);
    EXPECT_EQ(r.word.surface, "学生");
    EXPECT_TRUE(r.word.discovered);
    // N5 base 10 × confidence 1.2 × NEW 1.5 = 18.
    EXPECT_EQ(r.word.points, 18);
    EXPECT_EQ(m.score, 18);
    // The CPU answered 生 with 活 (生活) — its word teaches in the chain.
    ASSERT_EQ(m.chain.size(), 2u);
    EXPECT_EQ(m.chain[1].surface, "生活");
    EXPECT_FALSE(m.chain[1].byPlayer);
    EXPECT_EQ(m.table, "活");
    EXPECT_FLOAT_EQ(m.confidence, 1.25f);
}

TEST(JukugoPlay, AnInvalidPairOpensADefendableRiskEventNotAWrongBuzzer)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"生"};

    const MoveResult r = rules.play(m, 0, Side::Right, discovered); // 学+車 is no word
    EXPECT_FALSE(r.valid);
    ASSERT_TRUE(r.defenseOpened);
    ASSERT_TRUE(m.defense.has_value());
    EXPECT_EQ(m.hand.size(), 1u) << "the card stays; the move never happened";
    ASSERT_EQ(m.defense->leftOptions.size(), m.defense->leftReal.size());
    EXPECT_GE(m.defense->leftOptions.size(), 2u);

    // Construct the plausible reading: any real pick on each side wins.
    int leftPick = -1, rightPick = -1;
    for (std::size_t i = 0; i < m.defense->leftReal.size(); ++i)
    {
        if (m.defense->leftReal[i])
        {
            leftPick = static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < m.defense->rightReal.size(); ++i)
    {
        if (m.defense->rightReal[i])
        {
            rightPick = static_cast<int>(i);
        }
    }
    ASSERT_GE(leftPick, 0);
    ASSERT_GE(rightPick, 0);
    EXPECT_TRUE(rules.defend(m, leftPick, rightPick, discovered));
    // Justified exploration is free (§14.1).
    EXPECT_FLOAT_EQ(m.confidence, 1.2f);
    EXPECT_FALSE(m.defense.has_value());
}

TEST(JukugoPlay, AFailedDefenseCostsMoreThanSkippingIt)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match failed, skipped;
    for (Match *m : {&failed, &skipped})
    {
        m->table = "学";
        m->hand = {"車"};
        m->cpuHand = {"生"};
        ASSERT_TRUE(rules.play(*m, 0, Side::Right, discovered).defenseOpened);
    }

    int wrongLeft = -1;
    for (std::size_t i = 0; i < failed.defense->leftReal.size(); ++i)
    {
        if (!failed.defense->leftReal[i])
        {
            wrongLeft = static_cast<int>(i);
        }
    }
    ASSERT_GE(wrongLeft, 0);
    EXPECT_FALSE(rules.defend(failed, wrongLeft, 0, discovered));
    rules.acceptPenalty(skipped, discovered);

    EXPECT_FLOAT_EQ(failed.confidence, 1.2f - Match::kPenaltyFailedDefense);
    EXPECT_FLOAT_EQ(skipped.confidence, 1.2f - Match::kPenaltyAccept);
    EXPECT_LT(failed.confidence, skipped.confidence) << "a lost bet must cost more than folding";
}

/**
 * Field feedback: the only sign a defense had resolved was the quietly
 * smaller multiplier. The match now carries an explicit verdict — and a
 * FAILED defense also carries the real readings, which is the teaching
 * the lost bet buys. Folding learns nothing: information must cost.
 */
TEST(JukugoDefense, TheVerdictIsAnnouncedAndAFailureTeachesTheRealReadings)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車", "生"};
    m.cpuHand = {"車"};

    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    int wrongLeft = -1, realRight = -1;
    for (std::size_t i = 0; i < m.defense->leftReal.size(); ++i)
    {
        if (!m.defense->leftReal[i])
        {
            wrongLeft = static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < m.defense->rightReal.size(); ++i)
    {
        if (m.defense->rightReal[i])
        {
            realRight = static_cast<int>(i);
        }
    }
    ASSERT_GE(wrongLeft, 0);
    ASSERT_GE(realRight, 0);
    EXPECT_FALSE(rules.defend(m, wrongLeft, realRight, discovered));
    EXPECT_EQ(m.verdict, Match::DefenseVerdict::Failed);
    // 学 reads ガク; the truth line must say so.
    EXPECT_NE(m.verdictTruth.find("ガク"), std::string::npos) << m.verdictTruth;
    EXPECT_NE(m.verdictTruth.find("学"), std::string::npos) << m.verdictTruth;

    // The next action clears the announcement.
    ASSERT_TRUE(rules.play(m, 1, Side::Right, discovered).valid); // 学生
    EXPECT_EQ(m.verdict, Match::DefenseVerdict::None);
    EXPECT_TRUE(m.verdictTruth.empty());
}

TEST(JukugoDefense, AFoldIsAnnouncedButRevealsNothing)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"車"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    rules.acceptPenalty(m, discovered);
    EXPECT_EQ(m.verdict, Match::DefenseVerdict::Folded);
    EXPECT_TRUE(m.verdictTruth.empty()) << "folding must not be a cheap reveal";
}

TEST(JukugoDefense, ASuccessIsAnnouncedAsDefended)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"車"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    int l = -1, r = -1;
    for (std::size_t i = 0; i < m.defense->leftReal.size(); ++i)
    {
        if (m.defense->leftReal[i])
        {
            l = static_cast<int>(i);
        }
    }
    for (std::size_t i = 0; i < m.defense->rightReal.size(); ++i)
    {
        if (m.defense->rightReal[i])
        {
            r = static_cast<int>(i);
        }
    }
    ASSERT_TRUE(rules.defend(m, l, r, discovered));
    EXPECT_EQ(m.verdict, Match::DefenseVerdict::Defended);
    EXPECT_TRUE(m.verdictTruth.empty());
}

/**
 * A pair proven not-a-word is remembered for the match: the shells mark
 * it, and re-attempting it is a no-op — never a second defense, never a
 * second penalty (field feedback: an answered question must not charge
 * twice, or look clickable).
 */
TEST(JukugoDefense, AProvenNonWordIsRememberedAndNeverChargedTwice)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"車"};

    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    EXPECT_TRUE(m.tried("学", "車"));
    EXPECT_FALSE(m.tried("車", "学")) << "the other direction is a different question";
    rules.acceptPenalty(m, discovered);
    const float confidenceAfter = m.confidence;

    const MoveResult repeat = rules.play(m, 0, Side::Right, discovered);
    EXPECT_FALSE(repeat.valid);
    EXPECT_FALSE(repeat.defenseOpened);
    EXPECT_FALSE(m.defense.has_value());
    EXPECT_FLOAT_EQ(m.confidence, confidenceAfter) << "no second penalty for the same question";
}

TEST(JukugoEconomy, BruteForceAtTheFloorCostsTheTurnInstead)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車", "生"};
    m.cpuHand = {"活", "動"};
    m.confidence = Match::kConfidenceFloor;

    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    rules.acceptPenalty(m, discovered);
    // Confidence cannot fall further — so the CPU got to move: with 学 on
    // the table it has no word, so it drew or passed; either way the turn
    // was consumed.
    EXPECT_TRUE(m.cpuHand.size() > 2 || m.passes > 0)
        << "floored invalids must consume the turn or brute force is free";
}

TEST(JukugoEconomy, TheHintHalvesTheNextRewardOnly)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車", "生"};
    m.cpuHand = {"車"}; // no move for the CPU, deck empty → it will pass

    ASSERT_TRUE(rules.hint(m));
    EXPECT_EQ(m.hintCard, 1);
    EXPECT_TRUE(m.nextRewardHalved);

    const MoveResult r = rules.play(m, 1, Side::Right, discovered); // 学生
    ASSERT_TRUE(r.valid);
    // 10 × 1.2 × 1.5(NEW) × 0.5(hint) = 9.
    EXPECT_EQ(r.word.points, 9);
    EXPECT_FALSE(m.nextRewardHalved) << "the tax is on ONE word, not the match";
}

TEST(JukugoEnd, EmptyingTheHandWins)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"生"};
    m.cpuHand = {"車"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).valid);
    EXPECT_TRUE(m.over);
    EXPECT_TRUE(m.playerWon);
}

TEST(JukugoDiscovery, ANewWordIsNewOnceAcrossMatches)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"生", "車"};
    m.cpuHand = {"車"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).word.discovered);

    Match again;
    again.table = "学";
    again.hand = {"生", "車"};
    again.cpuHand = {"車"};
    EXPECT_FALSE(rules.play(again, 0, Side::Right, discovered).word.discovered)
        << "✨NEW belongs to the first meeting only";
}

/**
 * The match record (kotoba_match_log): a chess score sheet, one file per
 * session. Playtesting must produce evidence, not impressions — so the
 * notation is pinned here: headers open a match, one line per ply carries
 * the state trailer, and a result closes it.
 */
TEST(JukugoMatchLog, WritesAReadableScoreSheet)
{
    const auto dir =
        std::filesystem::temp_directory_path() / ("jkg-log-test-" + std::to_string(std::random_device{}()));
    {
        MatchLog log(dir.string());
        EXPECT_FALSE(log.active()) << "a session that plays nothing must leave no litter";

        Rules rules = makeRules();
        std::set<std::string> discovered;
        Match m;
        m.table = "学";
        m.hand = {"生", "車"};
        m.cpuHand = {"車"};
        m.deck = {"活"};
        log.beginMatch(m, "JukugoDominoes", "Tanuki");

        const MoveResult played = rules.play(m, 0, Side::Right, discovered);
        ASSERT_TRUE(played.valid);
        log.word(m, m.chain.front());
        log.invalid(m, "学", "車", true);
        log.defense(m, "failed", "学: ガク   車: シャ");
        log.exchanged(m, "車", true);
        // Every ply KIND must pass through here at least once: broke()
        // shipped self-deadlocked because no test ever called it (gdb on
        // a hung playtest found what the suite should have).
        log.broke(m, false, false, "\xE6\x99\xA9", "\xE6\x97\xA5", ""); // K 晩>日
        log.broke(m, true, true, "\xE8\xAA\x9E", "\xE8\xA8\x80",
                  " picked:1,2,3 key:["
                  "\xE8\xA8\x80"
                  "=1,2,3]"); // T 語>言 radical
        log.broke(m, true, false, "\xE8\xAA\x9E", "\xE4\xBA\x94",
                  " picked:1,2 key:["
                  "\xE8\xA8\x80"
                  "=1,2,3]"); // T 語>五 missed
        log.hint(m, "\xE7\x94\x9F");
        log.endMatch(m);
        EXPECT_TRUE(log.active());
    }

    // One file, and it says what happened.
    std::string text;
    for (const auto &entry : std::filesystem::directory_iterator(dir))
    {
        std::ifstream in(entry.path(), std::ios::binary);
        text.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    std::filesystem::remove_all(dir);

    EXPECT_NE(text.find("[Oya \"学\"]"), std::string::npos) << text;
    EXPECT_NE(text.find("[Opponent \"Tanuki\"]"), std::string::npos) << text;
    EXPECT_NE(text.find("学生 (がくせい)"), std::string::npos) << text;
    EXPECT_NE(text.find("! 学車 not-a-word -> defense"), std::string::npos) << text;
    EXPECT_NE(text.find("D failed [学: ガク"), std::string::npos) << text;
    EXPECT_NE(text.find("X out:車"), std::string::npos) << text;
    EXPECT_NE(text.find("K 晩>日"), std::string::npos) << text;
    // The cut lines carry their audit trail: what was picked, what the
    // keys were - "I picked exactly 土" is checkable from the log alone.
    EXPECT_NE(text.find("T 語>言 radical picked:1,2,3 key:[言=1,2,3]"), std::string::npos) << text;
    EXPECT_NE(text.find("T 語>五 missed picked:1,2 key:[言=1,2,3]"), std::string::npos) << text;
    EXPECT_NE(text.find("H shows:生"), std::string::npos) << text;
    EXPECT_NE(text.find("[Result "), std::string::npos) << text;
    // The state trailer rides every ply line: confidence, hand, yama.
    // Playing refilled the hand from the yama (D16), so the hand is back
    // to two and the yama is spent — the trailer must show exactly that.
    EXPECT_NE(text.find(" c1.25 h2 y0"), std::string::npos) << text;
}

/** A repeat of a proven non-word is a NO-OP and must announce itself as
 *  one — the match log read the old silent return as a fresh penalty. */
TEST(JukugoDefense, ARepeatedAttemptReportsItselfAsRepeated)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"生"};

    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    rules.acceptPenalty(m, discovered);
    const MoveResult again = rules.play(m, 0, Side::Right, discovered);
    EXPECT_TRUE(again.repeated);
    EXPECT_FALSE(again.valid);
    EXPECT_FALSE(again.defenseOpened);
}

/**
 * A card face is read at a glance, so it carries at most two on-yomi and
 * two kun-yomi. Field report: 生 hovered as
 * セイ・ショウ・い・い・い・う・うま・う・うまれ・う・お・は — twelve
 * entries, half of them repeats of one stem. The Reading Defense still
 * works from the same trimmed set: it needs two real options per column.
 */
TEST(JukugoCardFace, ShowsAtMostTwoReadingsOfEachKind)
{
    std::map<std::string, KanjiReadings> readings = smallReadings();
    // 生 as KANJIDIC hands it over, once okurigana is stripped: repeats
    // and all.
    readings["生"] = {{"セイ", "ショウ"},
                      {"い", "い", "い", "う", "うま", "う", "うまれ", "う", "お", "は"},
                      {"life", "genuine", "birth"},
                      5};
    Rules rules(buildGraph(smallPool()), readings, 7);

    // The rules see whatever the engine harvested; the ENGINE trims. What
    // this pins is the defense's own guarantee: two real options a column,
    // never a dozen, so the quiz stays a quiz.
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"生"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    ASSERT_TRUE(m.defense.has_value());
    EXPECT_LE(std::count(m.defense->leftReal.begin(), m.defense->leftReal.end(), true), 2);
    EXPECT_LE(std::count(m.defense->rightReal.begin(), m.defense->rightReal.end(), true), 2);
}

/* ── Crack and Cut (D17): a dead card is raw material, not a wall ───── */

namespace
{
/// smallReadings() plus parts for 晩-style cards: 語 splits into
/// 言(radical)+口+五, 質 into 貝(radical)+斤. Elements chosen so the
/// gained part is itself a pool kanji (言 chains via 言語). 語 also
/// carries Cut's answer key — the radical's stroke ordinals — while 質
/// deliberately does not: its Cut must be refused, its Crack allowed.
std::map<std::string, KanjiReadings> partReadings()
{
    auto readings = smallReadings();
    readings["語"].parts = {{"言", true}, {"口", false}, {"五", false}};
    readings["語"].radicals = {{"言", {0, 1, 2}}}; // fixture truth: 言 = first three
    readings["質"].parts = {{"貝", true}, {"斤", false}};
    // 去-shaped: TWO marked radicals (classical first). Naming either
    // exactly is knowledge; their union is nobody's answer.
    readings["大"].parts = {{"人", false}, {"一", false}};
    readings["大"].radicals = {{"人", {0, 2}}, {"一", {1}}};
    return readings;
}
} // namespace

TEST(JukugoBreak, CrackReplacesTheCardWithARandomPartAndEndsTheTurn)
{
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"語", "車"};
    m.cpuHand = {"生"};
    m.deck = {"内"};
    m.air = Match::kAir;

    const auto result = rules.crack(m, 0, discovered);
    ASSERT_TRUE(result.happened);
    EXPECT_FALSE(result.wasCut);
    EXPECT_EQ(result.broken, "語");
    const std::vector<std::string> expected{"言", "口", "五"};
    EXPECT_NE(std::find(expected.begin(), expected.end(), result.gained), expected.end());
    // The part IS the card now — the second hand of radicals is this hand.
    EXPECT_EQ(m.hand[0], result.gained);
    // Wordless turn: the CPU moved (or the pass count did).
    EXPECT_TRUE(m.passes >= 1 || m.chain.size() >= 1);
}

TEST(JukugoBreak, CutKeepsTheRadicalWhenExactlyItsStrokesAreNamed)
{
    // Naming the radical's strokes keeps it — deterministically, whatever
    // the seed, and whatever order the strokes were clicked in.
    for (uint32_t seed = 1; seed <= 10; ++seed)
    {
        Rules rules(buildGraph(smallPool()), partReadings(), seed);
        std::set<std::string> discovered;
        Match m;
        m.table = "学";
        m.hand = {"語"};
        m.cpuHand = {"生"};
        m.air = Match::kAir;
        const auto result = rules.cut(m, 0, {2, 0, 1}, discovered); // 言's strokes, any order
        ASSERT_TRUE(result.happened);
        EXPECT_TRUE(result.wasCut);
        EXPECT_TRUE(result.correct) << "exactly the radical's strokes";
        EXPECT_EQ(result.gained, "言");
        EXPECT_EQ(result.radicalElement, "言");
        EXPECT_EQ(m.hand[0], "言") << "you keep exactly what you named";
    }
}

TEST(JukugoBreak, CutMissedIsACrackWithAQuizAttached)
{
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"語"};
    m.cpuHand = {"生"};
    m.air = Match::kAir;
    // One stroke short of the radical: a subset is NOT the radical.
    const auto result = rules.cut(m, 0, {0, 1}, discovered);
    ASSERT_TRUE(result.happened);
    EXPECT_TRUE(result.wasCut);
    EXPECT_FALSE(result.correct);
    EXPECT_EQ(result.radicalElement, "言") << "the miss teaches the truth";
    const std::vector<std::string> expected{"言", "口", "五"};
    EXPECT_NE(std::find(expected.begin(), expected.end(), result.gained), expected.end())
        << "a miss shatters: chance picks the part";
    EXPECT_EQ(m.hand[0], result.gained);
}

TEST(JukugoBreak, EitherMarkedRadicalIsACorrectCut)
{
    // The 去 lesson, pinned: a field log showed "picked exactly 土" being
    // failed because the two marked radicals were unioned into one
    // unwinnable key. Each answer stands alone now.
    for (const auto &pick : {std::vector<int>{0, 2}, std::vector<int>{1}})
    {
        Rules rules(buildGraph(smallPool()), partReadings(), 7);
        std::set<std::string> discovered;
        Match m;
        m.table = "学";
        m.hand = {"大"};
        m.cpuHand = {"生"};
        m.air = Match::kAir;
        const auto result = rules.cut(m, 0, pick, discovered);
        ASSERT_TRUE(result.happened);
        EXPECT_TRUE(result.correct) << "naming either marked radical exactly is knowledge";
        EXPECT_EQ(result.gained, pick.size() == 2 ? "人" : "一") << "you keep the one you named";
        EXPECT_EQ(result.radicalElement, "人") << "the classical one is the teach line";
    }
    // The union of both answers is NOT an answer.
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"大"};
    m.cpuHand = {"生"};
    m.air = Match::kAir;
    const auto result = rules.cut(m, 0, {0, 1, 2}, discovered);
    ASSERT_TRUE(result.happened);
    EXPECT_FALSE(result.correct) << "the whole kanji is not a radical";
    EXPECT_EQ(result.namedStrokes, (std::vector<int>{0, 1, 2})) << "the pick is preserved for the log";
}

TEST(JukugoBreak, CutIsRefusedWithoutAnAnswerKeyButCrackStillWorks)
{
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"質"}; // parts known, radical strokes NOT on file
    m.cpuHand = {"生"};
    EXPECT_FALSE(rules.canCut("質"));
    const auto cutResult = rules.cut(m, 0, {0, 1}, discovered);
    EXPECT_FALSE(cutResult.happened) << "a quiz with no answer must not be asked";
    EXPECT_EQ(m.passes, 0);
    const auto crackResult = rules.crack(m, 0, discovered);
    EXPECT_TRUE(crackResult.happened) << "the blind break needs no key";
}

TEST(JukugoBreak, AKanjiWithoutKnownPartsRefusesToBreak)
{
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"}; // no parts harvested for 車 in this fixture
    m.cpuHand = {"生"};
    const auto crackResult = rules.crack(m, 0, discovered);
    EXPECT_FALSE(crackResult.happened);
    const auto cutResult = rules.cut(m, 0, {0}, discovered);
    EXPECT_FALSE(cutResult.happened);
    EXPECT_EQ(m.hand[0], "車") << "a refused break changes nothing";
    EXPECT_EQ(m.passes, 0) << "and costs nothing";
}

TEST(JukugoBreak, TheGainedPartPlaysOnLikeAnyCard)
{
    Rules rules(buildGraph(smallPool()), partReadings(), 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "言"; // pretend the chain ended on 言
    m.hand = {"語"};
    m.cpuHand = {"生"};
    // Give the player 語 the ordinary way instead: play 言+語=言語.
    const auto result = rules.play(m, 0, Side::Right, discovered);
    EXPECT_TRUE(result.valid) << "a part in the world graph forms words like any kanji";
}

TEST(JukugoDeal, AHandNeverHoldsTwoCopiesOfOneKanji)
{
    // The deck is a multiset by design (D16) — the HAND is not (field
    // report: two 一 side by side read as a bug, and the copy is dead
    // weight there).
    for (uint32_t seed = 1; seed <= 25; ++seed)
    {
        Rules rules = makeRules(seed);
        Match m;
        ASSERT_TRUE(rules.deal(m)) << "seed " << seed;
        std::set<std::string> unique(m.hand.begin(), m.hand.end());
        EXPECT_EQ(unique.size(), m.hand.size()) << "seed " << seed << " dealt a duplicate";
        std::set<std::string> cpuUnique(m.cpuHand.begin(), m.cpuHand.end());
        EXPECT_EQ(cpuUnique.size(), m.cpuHand.size()) << "seed " << seed << " (cpu)";
    }
}

/* ── D19/D20: on-yomi defenses and a Tanuki that fights ─────────────── */

TEST(JukugoDefense, OnlyOnYomiDefendsAndOwnKunIsTheTrap)
{
    // Field ruling (D19): compounds bind with Chinese readings, so the
    // defense accepts ONLY on-yomi — and the kanji's own kun becomes the
    // best wrong answer on the card.
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"生"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened); // 学車 is not a word
    ASSERT_TRUE(m.defense.has_value());

    // 車: on シャ real; kun trap present — shown as クルマ, because the
    // whole card wears katakana (D19a: the script must not leak which
    // options are on-yomi).
    int kunAt = -1;
    for (std::size_t i = 0; i < m.defense->rightOptions.size(); ++i)
    {
        if (m.defense->rightOptions[i] == "シャ")
        {
            EXPECT_TRUE(m.defense->rightReal[i]) << "the on reading is the compound reading";
        }
        if (m.defense->rightOptions[i] == "クルマ")
        {
            EXPECT_FALSE(m.defense->rightReal[i]) << "own kun is the trap, not an answer";
            kunAt = static_cast<int>(i);
        }
        const auto optCps = UnicodeConvert::detail::utf8ToUtf32(m.defense->rightOptions[i]);
        EXPECT_FALSE(std::any_of(optCps.begin(), optCps.end(), [](char32_t c) { return c >= 0x3041 && c <= 0x3096; }))
            << "no hiragana on the card: " << m.defense->rightOptions[i];
    }
    ASSERT_NE(kunAt, -1) << "the kun trap must be on the card";
    int leftReal = -1;
    for (std::size_t i = 0; i < m.defense->leftReal.size(); ++i)
    {
        if (m.defense->leftReal[i])
        {
            EXPECT_EQ(m.defense->leftOptions[i], "ガク") << "学 defends only with its on";
            leftReal = static_cast<int>(i);
        }
    }
    ASSERT_NE(leftReal, -1);

    // Falling for the kun fails the defense, and the truth teaches the
    // on readings ONLY — the answer key, not the dictionary.
    EXPECT_FALSE(rules.defend(m, leftReal, kunAt, discovered));
    EXPECT_EQ(m.verdict, Match::DefenseVerdict::Failed);
    EXPECT_NE(m.verdictTruth.find("シャ"), std::string::npos) << m.verdictTruth;
    EXPECT_EQ(m.verdictTruth.find("くるま"), std::string::npos) << m.verdictTruth;
}

TEST(JukugoDefense, AKunOnlyKanjiDefendsWithItsKun)
{
    // 畑-shaped kanji have no on at all; their compound reading IS their
    // kun, so the fallback keeps their defenses winnable.
    auto readings = smallReadings();
    readings["車"] = {{}, {"くるま"}};
    Rules rules(buildGraph(smallPool()), readings, 7);
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"車"};
    m.cpuHand = {"生"};
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).defenseOpened);
    ASSERT_TRUE(m.defense.has_value());
    bool kunIsReal = false;
    for (std::size_t i = 0; i < m.defense->rightOptions.size(); ++i)
    {
        kunIsReal = kunIsReal || (m.defense->rightOptions[i] == "クルマ" && m.defense->rightReal[i]);
    }
    EXPECT_TRUE(kunIsReal) << "kun-only fallback answers wear katakana like everything else";
}

TEST(JukugoCpu, CruelTanukiNarrowsTheBoardSteadyPlaysCommon)
{
    // D20: from 生, Tanuki can answer 生活 (活 keeps 2 doors open) or
    // 生涯 (涯 is a dead end). Cruel squeezes; Steady plays the common
    // word. Same position, different opponents — measurable in the log.
    for (const bool cruel : {true, false})
    {
        Rules rules = makeRules();
        std::set<std::string> discovered;
        Match m;
        m.table = "学";
        m.hand = {"生"};
        m.cpuHand = {"活", "涯"};
        m.deck = {"内"}; // refill keeps the hand alive: no going-out before the reply
        m.tactic = cruel ? Match::CpuTactic::Cruel : Match::CpuTactic::Steady;
        m.air = Match::kAir;
        ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).valid); // 学生
        ASSERT_GE(m.chain.size(), 2u) << "Tanuki must have replied";
        EXPECT_EQ(m.chain.back().surface, cruel ? "生涯" : "生活");
        EXPECT_EQ(m.table, cruel ? "涯" : "活");
    }
}

TEST(JukugoCpu, AStuckTanukiSaysSo)
{
    Rules rules = makeRules();
    std::set<std::string> discovered;
    Match m;
    m.table = "学";
    m.hand = {"生"};
    m.cpuHand = {"質"}; // nothing continues 生 for it, and the deck is no help
    m.deck = {"内"};
    m.air = Match::kAir;
    ASSERT_TRUE(rules.play(m, 0, Side::Right, discovered).valid); // 学生 → table 生
    EXPECT_TRUE(m.cpuExchanged) << "the shell announces a stuck opponent (D18)";
}
