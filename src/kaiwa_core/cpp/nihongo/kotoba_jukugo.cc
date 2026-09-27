/**
 * @file kotoba_jukugo.cc
 * @brief Jukugo Dominoes match rules (PC prototype of the GDD's §58 MVP).
 */

#include "nihongo/kotoba_jukugo.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <cmath>
#include <functional>

namespace Kotoba::Jukugo
{
namespace
{
bool isKanji(char32_t c)
{
    return (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF);
}

/// Hiragana → katakana, everything else untouched (ぁ..ゖ shift by 0x60).
/// The defense card wears ONE script (D19a): KANJIDIC hands on-yomi
/// over in katakana and kun in hiragana, so once only on-yomi defends
/// (D19) the script alone betrayed the answer — the katakana options
/// were always the real ones (field: "it's too easy to guess"). Shown
/// uniformly, the quiz asks about sound, not spelling.
std::string toKatakana(const std::string &kana)
{
    std::u32string cps = UnicodeConvert::detail::utf8ToUtf32(kana);
    for (auto &c : cps)
    {
        if (c >= 0x3041 && c <= 0x3096)
        {
            c += 0x60;
        }
    }
    return UnicodeConvert::detail::utf32ToUtf8(cps);
}

/// The two kanji of a surface, or empty when it is not a two-kanji word.
std::vector<std::string> twoKanjiOf(const std::string &surface)
{
    const std::u32string cps = UnicodeConvert::detail::utf8ToUtf32(surface);
    if (cps.size() != 2 || !isKanji(cps[0]) || !isKanji(cps[1]))
    {
        return {};
    }
    return {UnicodeConvert::detail::utf32ToUtf8(std::u32string(1, cps[0])),
            UnicodeConvert::detail::utf32ToUtf8(std::u32string(1, cps[1]))};
}
} // namespace

const Edge *Graph::find(const std::string &left, const std::string &right) const
{
    const auto it = words.find({left, right});
    return it == words.end() ? nullptr : &it->second;
}

int Graph::degree(const std::string &kanji) const
{
    int d = 0;
    if (const auto it = rightOf.find(kanji); it != rightOf.end())
    {
        d += static_cast<int>(it->second.size());
    }
    if (const auto it = leftOf.find(kanji); it != leftOf.end())
    {
        d += static_cast<int>(it->second.size());
    }
    return d;
}

Graph buildGraph(const std::vector<PoolWord> &pool)
{
    Graph g;
    for (const auto &w : pool)
    {
        const auto parts = twoKanjiOf(w.surface);
        if (parts.empty() || parts[0] == parts[1])
        {
            continue; // 人々-style doublings need a card the deal cannot promise
        }
        const std::pair<std::string, std::string> key{parts[0], parts[1]};
        if (g.words.contains(key))
        {
            continue; // first pool entry wins; the pool is priority-ordered
        }
        g.words.emplace(key, Edge{w.surface, w.reading, w.meaning, w.jlpt});
        g.rightOf[parts[0]].push_back(parts[1]);
        g.leftOf[parts[1]].push_back(parts[0]);
    }
    return g;
}

int baseScore(const std::string &jlpt)
{
    // Hypothesis (§33): useful-but-less-obvious words outscore trivial
    // ones; unknown-level words sit between N4 and N3 rather than being
    // treated as treasures — raw rarity must not dominate (§32).
    if (jlpt == "N5")
    {
        return 10;
    }
    if (jlpt == "N4")
    {
        return 14;
    }
    if (jlpt == "N3")
    {
        return 18;
    }
    if (jlpt == "N2")
    {
        return 24;
    }
    if (jlpt == "N1")
    {
        return 30;
    }
    return 16;
}

Rules::Rules(Graph graph, std::map<std::string, KanjiReadings> readings, uint32_t seed)
    : graph_(std::move(graph)), readings_(std::move(readings)), rng_(seed == 0 ? 1 : seed)
{
}

uint32_t nextRand32(uint32_t &state)
{
    // xorshift32: deterministic per seed, so a match can be replayed in a test.
    state ^= state << 13;
    state ^= state >> 17;
    state ^= state << 5;
    return state;
}

uint32_t Rules::nextRand()
{
    return nextRand32(rng_);
}

bool Rules::deal(Match &m)
{
    // Redeal until the starting hand carries a FULL-hand plan and the CPU
    // a workable one (§38 + field feedback: "10 cards and one possible
    // combination" is not a game — openings alone left mid-game deserts).
    // The best attempt is kept as fallback so a sparse pool still deals.
    Match best;
    int bestQuality = -1;
    for (int attempt = 0; attempt < 24; ++attempt) // [H]
    {
        Match candidate;
        if (!dealOnce(candidate))
        {
            continue;
        }
        std::vector<std::string> plan;
        const int mine = longestChain(candidate.table, candidate.hand, &plan);
        const int theirs = longestChain(candidate.table, candidate.cpuHand);
        candidate.plannedChain = std::move(plan);
        // Certificate thresholds tuned to the 4-card hand: a 3-chain plan
        // plus a CPU opener is the simulation's accepted deal. [H]
        if (mine >= std::min<int>(3, Match::kHandSize) && theirs >= 1)
        {
            m = std::move(candidate);
            return true;
        }
        const int quality = mine * 2 + std::min(theirs, 5);
        if (quality > bestQuality)
        {
            bestQuality = quality;
            best = std::move(candidate);
        }
    }
    if (bestQuality < 0)
    {
        return false;
    }
    m = std::move(best);
    return true;
}

std::string growDenseWorld(const Graph &graph, uint32_t &state, int worldSize, std::set<std::string> &world)
{
    std::vector<std::string> starts;
    for (const auto &[kanji, outs] : graph.rightOf)
    {
        const int d = graph.degree(kanji);
        if (d >= 4 && d <= 14)
        {
            starts.push_back(kanji);
        }
    }
    if (starts.empty())
    {
        for (const auto &[kanji, outs] : graph.rightOf)
        {
            if (graph.degree(kanji) >= 2)
            {
                starts.push_back(kanji);
            }
        }
    }
    if (starts.empty())
    {
        return {};
    }
    const std::string table = starts[nextRand32(state) % starts.size()];

    world = {table};
    const auto internalDegree = [&](const std::string &k)
    {
        int internal = 0;
        for (const auto &w : world)
        {
            internal += graph.find(k, w) != nullptr ? 1 : 0;
            internal += graph.find(w, k) != nullptr ? 1 : 0;
        }
        return internal;
    };
    while (static_cast<int>(world.size()) < worldSize)
    {
        std::vector<std::string> best;
        int bestScore = 0;
        for (const auto &k : world)
        {
            const auto consider = [&](const std::string &n)
            {
                if (world.contains(n))
                {
                    return;
                }
                const int score = internalDegree(n);
                if (score > bestScore)
                {
                    bestScore = score;
                    best.clear();
                }
                if (score == bestScore)
                {
                    best.push_back(n);
                }
            };
            if (const auto it = graph.rightOf.find(k); it != graph.rightOf.end())
            {
                for (const auto &n : it->second)
                {
                    consider(n);
                }
            }
            if (const auto it = graph.leftOf.find(k); it != graph.leftOf.end())
            {
                for (const auto &n : it->second)
                {
                    consider(n);
                }
            }
        }
        if (best.empty())
        {
            break; // component exhausted
        }
        world.insert(best[nextRand32(state) % best.size()]);
    }
    return table;
}

bool Rules::dealOnce(Match &m)
{
    m = Match{};

    // ONE SMALL DENSE WORLD (field redesign). The old wide-region deal
    // died in play: after a single exchange of moves the table lands on
    // the opponent's card, which a diffuse 40-kanji region rarely
    // connects to — 70% dead turns in simulation. Dominoes works because
    // the universe is tiny and everything connects; this grows ~kWorldSize
    // kanji around the start, each pick maximising INTERNAL edges, and
    // deals BOTH hands and the whole pool from it (simulation: dead turns
    // 70%→~45%, stalls 95%→~25%, tools/jukugo_hand_size_sim.py).
    std::set<std::string> world;
    m.table = growDenseWorld(graph_, rng_, Match::kWorldSize, world);
    if (m.table.empty())
    {
        return false;
    }
    if (static_cast<int>(world.size()) < Match::kHandSize * 2 + 3)
    {
        return false; // too sparse even for two hands and a working pool
    }

    // The deck is a MULTISET, as a domino set is (D16). One card per kanji
    // let a hub like 生 be used exactly once a match, which is why the
    // chain kept dying; copies by connectivity restore the texture that
    // makes dominoes work — measured: dead turns 49%→44%, words 18→25.
    std::vector<std::string> deck;
    for (const auto &kanji : world)
    {
        if (kanji == m.table)
        {
            continue;
        }
        int partners = 0;
        for (const auto &other : world)
        {
            partners +=
                other != kanji && (graph_.find(kanji, other) != nullptr || graph_.find(other, kanji) != nullptr);
        }
        const int copies = 1 + std::min(Match::kDeckCopies - 1, partners / Match::kPartnersPerCopy);
        deck.insert(deck.end(), static_cast<std::size_t>(copies), kanji);
    }
    if (static_cast<int>(deck.size()) < Match::kHandSize * 2 + 6)
    {
        return false;
    }
    for (std::size_t i = deck.size(); i > 1; --i)
    {
        std::swap(deck[i - 1], deck[nextRand() % i]);
    }
    m.deck = std::move(deck);
    while (static_cast<int>(m.hand.size()) < Match::kHandSize && !m.deck.empty())
    {
        m.hand.push_back(drawAvoiding(m.deck, m.hand));
    }
    while (static_cast<int>(m.cpuHand.size()) < Match::kHandSize && !m.deck.empty())
    {
        m.cpuHand.push_back(drawAvoiding(m.deck, m.cpuHand));
    }
    m.air = Match::kAir;
    return true;
}

/// Draw from @p deck avoiding kanji @p hand already holds (field report:
/// two 一 in one hand — the multiset deck is deliberate, a duplicated
/// HAND card is dead weight). Falls back to any card when only
/// duplicates remain.
std::string Rules::drawAvoiding(std::vector<std::string> &deck, const std::vector<std::string> &hand)
{
    if (deck.empty())
    {
        return {};
    }
    std::vector<std::size_t> fresh;
    for (std::size_t i = 0; i < deck.size(); ++i)
    {
        if (std::find(hand.begin(), hand.end(), deck[i]) == hand.end())
        {
            fresh.push_back(i);
        }
    }
    const std::size_t at = fresh.empty() ? (nextRand() % deck.size()) : fresh[nextRand() % fresh.size()];
    std::string card = deck[at];
    deck.erase(deck.begin() + static_cast<long long>(at));
    return card;
}

int Rules::scoreWord(const Edge &edge, float confidence, bool discovered, bool halved) const
{
    float value = static_cast<float>(baseScore(edge.jlpt)) * confidence;
    if (discovered)
    {
        value *= 1.5f; // ✨NEW (§34) — hypothesis
    }
    if (halved)
    {
        value *= 0.5f; // the hint already told you the move (§20)
    }
    return static_cast<int>(std::lround(value));
}

Defense buildDefenseCard(const std::string &left, const std::string &right,
                         const std::map<std::string, KanjiReadings> &readings, uint32_t &state)
{
    Defense d;
    d.left = left;
    d.right = right;

    // Distractors are real readings of OTHER kanji in this match's world —
    // plausible kana, wrong kanji (§50 keeps harder distractors for later).
    std::vector<std::string> foreign;
    for (const auto &[kanji, r] : readings)
    {
        if (kanji == left || kanji == right)
        {
            continue;
        }
        foreign.insert(foreign.end(), r.on.begin(), r.on.end());
        foreign.insert(foreign.end(), r.kun.begin(), r.kun.end());
    }

    const auto roll = [&state]() -> uint32_t { return nextRand32(state); };
    const auto column = [&](const std::string &kanji, std::vector<std::string> &options, std::vector<bool> &real)
    {
        // ONLY on-yomi is a compound reading (D19, field ruling: "defend
        // should naturally approve only Chinese readings"). A kanji's own
        // kun readings become the TRAP options — plausible, familiar, and
        // exactly wrong: the quiz now tests on/kun discrimination, not
        // kana recognition. Kun-only kanji (畑-shaped) fall back to kun,
        // because their compound reading IS their kun.
        std::vector<std::string> own;
        std::vector<std::string> traps;
        if (const auto it = readings.find(kanji); it != readings.end())
        {
            own = it->second.on;
            if (own.empty())
            {
                own = it->second.kun;
            }
            else
            {
                traps = it->second.kun;
            }
        }
        if (own.size() > 2)
        {
            own.resize(2); // two real slots keep guessing at 4×4 honest
        }
        for (const auto &r : own)
        {
            options.push_back(toKatakana(r)); // one script for the whole card (D19a)
            real.push_back(true);
        }
        for (const auto &r : traps)
        {
            if (options.size() >= 4)
            {
                break;
            }
            const std::string kata = toKatakana(r);
            if (std::find(options.begin(), options.end(), kata) == options.end())
            {
                options.push_back(kata);
                real.push_back(false);
            }
        }
        std::size_t stuck = 0;
        while (options.size() < 4 && !foreign.empty() && stuck < 64)
        {
            const std::string pick = toKatakana(foreign[roll() % foreign.size()]);
            if (std::find(options.begin(), options.end(), pick) == options.end())
            {
                options.push_back(pick);
                real.push_back(false);
            }
            else
            {
                ++stuck; // tiny worlds cannot fill four distinct options
            }
        }
        // Shuffle options and their flags together. vector<bool> hands out
        // proxies std::swap refuses, hence the spelled-out exchange.
        for (std::size_t i = options.size(); i > 1; --i)
        {
            const std::size_t j = roll() % i;
            std::swap(options[i - 1], options[j]);
            const bool flag = real[i - 1];
            real[i - 1] = real[j];
            real[j] = flag;
        }
    };
    column(left, d.leftOptions, d.leftReal);
    column(right, d.rightOptions, d.rightReal);
    return d;
}

Defense Rules::buildDefense(const std::string &left, const std::string &right, int cardIndex, Side side) const
{
    // One stream for BOTH columns, derived rather than advanced: a const
    // method must leave the member state where it found it.
    uint32_t state = rng_ ^ 0x9E3779B9u;
    Defense d = buildDefenseCard(left, right, readings_, state);
    d.cardIndex = cardIndex;
    d.side = side;
    return d;
}

MoveResult Rules::play(Match &m, int index, Side side, std::set<std::string> &everDiscovered)
{
    MoveResult result;
    if (m.over || m.defense.has_value() || index < 0 || index >= static_cast<int>(m.hand.size()))
    {
        return result;
    }
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    m.cpuExchanged = false;
    const std::string card = m.hand[static_cast<std::size_t>(index)];
    const std::string left = side == Side::Left ? card : m.table;
    const std::string right = side == Side::Left ? m.table : card;

    const Edge *edge = graph_.find(left, right);
    if (edge == nullptr)
    {
        if (!m.triedWords.insert(left + right).second)
        {
            // Already proven not-a-word this match: a repeat attempt is a
            // no-op, never a second penalty. The shells mark these.
            result.repeated = true;
            return result;
        }
        // A risk event, not a scolding (§12). No readings to quiz with →
        // the flat penalty applies directly and play continues.
        const bool leftKnown =
            readings_.contains(left) && !(readings_.at(left).on.empty() && readings_.at(left).kun.empty());
        const bool rightKnown =
            readings_.contains(right) && !(readings_.at(right).on.empty() && readings_.at(right).kun.empty());
        if (leftKnown && rightKnown)
        {
            m.defense = buildDefense(left, right, index, side);
            result.defenseOpened = true;
        }
        else
        {
            applyInvalidPenalty(m, Match::kPenaltyAccept, everDiscovered);
        }
        return result;
    }

    const bool discovered = everDiscovered.insert(edge->surface).second;
    PlayedWord word{edge->surface, edge->reading,
                    edge->meaning, scoreWord(*edge, m.confidence, discovered, m.nextRewardHalved),
                    discovered,    true};
    m.nextRewardHalved = false;
    m.hintCard = -1;
    m.score += word.points;
    m.chain.push_back(word);
    m.table = card;
    m.hand.erase(m.hand.begin() + index);
    // Refill from the yama: the hand is a WORKING SET, not an allowance
    // (D16). Spending the hand made 8 words the ceiling of a match; the
    // yama is now the clock, and a match runs the vision's 15-25 words.
    if (!m.deck.empty())
    {
        m.hand.push_back(drawAvoiding(m.deck, m.hand));
    }
    m.confidence = std::min(Match::kConfidenceCap, m.confidence + Match::kConfidenceRecover);
    m.passes = 0;

    result.valid = true;
    result.word = word;

    if (m.hand.empty())
    {
        finish(m, true);
        return result;
    }
    cpuTurn(m, everDiscovered);
    return result;
}

void Rules::applyInvalidPenalty(Match &m, float penalty, std::set<std::string> &everDiscovered)
{
    // Principle 5 backstop: once confidence is already on the floor, the
    // multiplier can no longer brake brute force — so a floored invalid
    // costs the TURN instead. Soft punishment (§16), escalating cost.
    const bool alreadyFloored = m.confidence <= Match::kConfidenceFloor + 0.001f;
    m.confidence = std::max(Match::kConfidenceFloor, m.confidence - penalty);
    if (alreadyFloored)
    {
        cpuTurn(m, everDiscovered);
    }
}

bool Rules::defend(Match &m, int leftPick, int rightPick, std::set<std::string> &everDiscovered)
{
    if (!m.defense.has_value())
    {
        return false;
    }
    const Defense d = *m.defense;
    const bool ok = leftPick >= 0 && leftPick < static_cast<int>(d.leftReal.size()) &&
                    d.leftReal[static_cast<std::size_t>(leftPick)] && rightPick >= 0 &&
                    rightPick < static_cast<int>(d.rightReal.size()) &&
                    d.rightReal[static_cast<std::size_t>(rightPick)];
    m.defense.reset();
    if (ok)
    {
        // Success costs nothing: the exploration was justified (§14.1).
        m.verdict = Match::DefenseVerdict::Defended;
        m.verdictTruth.clear();
        return true;
    }
    // Full penalty — and the truth: a lost bet at least buys the real
    // readings, which is the teaching moment the quiz was pointing at.
    // (Folding deliberately learns nothing; information must cost.)
    m.verdict = Match::DefenseVerdict::Failed;
    const auto realOf = [this](const std::string &kanji) -> std::string
    {
        // The answer key, not the dictionary: on-yomi only — what the
        // defense accepts (D19) — with kun as the kun-only fallback.
        std::string out;
        if (const auto it = readings_.find(kanji); it != readings_.end())
        {
            const auto &list = it->second.on.empty() ? it->second.kun : it->second.on;
            for (const auto &r : list)
            {
                out += out.empty() ? r : ("\xE3\x83\xBB" + r); // ・
            }
        }
        return out.empty() ? "?" : out;
    };
    m.verdictTruth = d.left + ": " + realOf(d.left) + "   " + d.right + ": " + realOf(d.right);
    applyInvalidPenalty(m, Match::kPenaltyFailedDefense, everDiscovered);
    return false;
}

void Rules::acceptPenalty(Match &m, std::set<std::string> &everDiscovered)
{
    if (!m.defense.has_value())
    {
        return;
    }
    m.defense.reset();
    m.verdict = Match::DefenseVerdict::Folded;
    m.verdictTruth.clear();
    applyInvalidPenalty(m, Match::kPenaltyAccept, everDiscovered);
}

const std::vector<KanjiReadings::Part> *Rules::partsOf(const std::string &kanji) const
{
    const auto it = readings_.find(kanji);
    return it == readings_.end() || it->second.parts.empty() ? nullptr : &it->second.parts;
}

Rules::BreakResult Rules::crack(Match &m, int index, std::set<std::string> &everDiscovered)
{
    BreakResult result;
    if (m.over || m.defense.has_value() || index < 0 || index >= static_cast<int>(m.hand.size()))
    {
        return result;
    }
    const auto *parts = partsOf(m.hand[static_cast<std::size_t>(index)]);
    if (parts == nullptr)
    {
        return result; // this kanji does not split; the shell says so
    }
    result.happened = true;
    result.broken = m.hand[static_cast<std::size_t>(index)];
    result.gained = (*parts)[nextRand() % parts->size()].element;
    m.hand[static_cast<std::size_t>(index)] = result.gained;
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    // A break is a wordless turn: strategy, not scoring.
    ++m.passes;
    if (m.passes >= Match::kStallLimit)
    {
        finish(m, false);
        return result;
    }
    cpuTurn(m, everDiscovered);
    return result;
}

bool Rules::canCut(const std::string &kanji) const
{
    // Parts feed the shatter-on-miss; the radical answers are the quiz.
    const auto it = readings_.find(kanji);
    return it != readings_.end() && !it->second.parts.empty() && !it->second.radicals.empty();
}

Rules::BreakResult Rules::cut(Match &m, int index, const std::vector<int> &strokes,
                              std::set<std::string> &everDiscovered)
{
    BreakResult result;
    if (m.over || m.defense.has_value() || index < 0 || index >= static_cast<int>(m.hand.size()))
    {
        return result;
    }
    const std::string &card = m.hand[static_cast<std::size_t>(index)];
    if (!canCut(card))
    {
        return result;
    }
    const auto &face = readings_.at(card);

    result.happened = true;
    result.wasCut = true;
    result.broken = card;
    result.radicalElement = face.radicals.front().element; // the classical one teaches
    // The quiz is the strokes themselves (field design): name EXACTLY the
    // strokes of A radical — any one of the marked answers, because 去 is
    // 土 by Nelson and 厶 traditionally, and either is knowledge (D17a).
    // Anything else shatters the kanji and chance decides, as a crack.
    std::vector<int> named(strokes);
    std::sort(named.begin(), named.end());
    named.erase(std::unique(named.begin(), named.end()), named.end());
    result.namedStrokes = named;
    const auto hit = std::find_if(face.radicals.begin(), face.radicals.end(),
                                  [&](const KanjiReadings::RadicalAnswer &answer) { return named == answer.strokes; });
    result.correct = hit != face.radicals.end();
    result.gained = result.correct ? hit->element : face.parts[nextRand() % face.parts.size()].element;
    m.hand[static_cast<std::size_t>(index)] = result.gained;
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    ++m.passes;
    if (m.passes >= Match::kStallLimit)
    {
        finish(m, false);
        return result;
    }
    cpuTurn(m, everDiscovered);
    return result;
}

bool Rules::playerHasMove(const Match &m) const
{
    for (const auto &card : m.hand)
    {
        if (graph_.find(card, m.table) != nullptr || graph_.find(m.table, card) != nullptr)
        {
            return true;
        }
    }
    return false;
}

int Rules::longestChain(const std::string &table, const std::vector<std::string> &hand,
                        std::vector<std::string> *words) const
{
    // Exhaustive DFS over (table, used-mask): ≤8 cards → ≤256 masks per
    // table kanji, trivial. This is the deal's playability oracle.
    const int n = static_cast<int>(hand.size());
    std::map<std::pair<std::string, unsigned>, std::pair<int, std::vector<std::string>>> memo;

    const std::function<std::pair<int, std::vector<std::string>>(const std::string &, unsigned)> best =
        [&](const std::string &tbl, unsigned used) -> std::pair<int, std::vector<std::string>>
    {
        const auto key = std::make_pair(tbl, used);
        if (const auto it = memo.find(key); it != memo.end())
        {
            return it->second;
        }
        std::pair<int, std::vector<std::string>> top{0, {}};
        for (int i = 0; i < n; ++i)
        {
            if (used & (1u << i))
            {
                continue;
            }
            for (const bool leftSide : {true, false})
            {
                const Edge *e = leftSide ? graph_.find(hand[static_cast<std::size_t>(i)], tbl)
                                         : graph_.find(tbl, hand[static_cast<std::size_t>(i)]);
                if (e == nullptr)
                {
                    continue;
                }
                auto sub = best(hand[static_cast<std::size_t>(i)], used | (1u << i));
                if (sub.first + 1 > top.first)
                {
                    top.first = sub.first + 1;
                    top.second.clear();
                    top.second.push_back(e->surface);
                    top.second.insert(top.second.end(), sub.second.begin(), sub.second.end());
                }
            }
        }
        memo.emplace(key, top);
        return top;
    };

    auto result = best(table, 0u);
    if (words != nullptr)
    {
        *words = std::move(result.second);
    }
    return result.first;
}

std::vector<std::string> Rules::possibilityTree(const Match &m, int maxDepth, std::size_t maxLines) const
{
    std::vector<std::string> lines;
    const int n = static_cast<int>(m.hand.size());
    const std::function<void(const std::string &, unsigned, int)> walk =
        [&](const std::string &tbl, unsigned used, int depth)
    {
        if (depth >= maxDepth || lines.size() >= maxLines)
        {
            return;
        }
        for (int i = 0; i < n && lines.size() < maxLines; ++i)
        {
            if (used & (1u << i))
            {
                continue;
            }
            const std::string &card = m.hand[static_cast<std::size_t>(i)];
            for (const bool leftSide : {true, false})
            {
                const Edge *e = leftSide ? graph_.find(card, tbl) : graph_.find(tbl, card);
                if (e == nullptr)
                {
                    continue;
                }
                std::string line(static_cast<std::size_t>(depth) * 2, ' ');
                line += e->surface;
                line += leftSide ? "  (" + card + " left)" : "  (" + card + " right)";
                lines.push_back(std::move(line));
                walk(card, used | (1u << i), depth + 1);
            }
        }
    };
    walk(m.table, 0u, 0);
    return lines;
}

bool Rules::hint(Match &m)
{
    if (m.over || m.defense.has_value())
    {
        return false;
    }
    for (std::size_t i = 0; i < m.hand.size(); ++i)
    {
        if (graph_.find(m.hand[i], m.table) != nullptr)
        {
            m.hintCard = static_cast<int>(i);
            m.hintSide = Side::Left;
            m.nextRewardHalved = true;
            return true;
        }
        if (graph_.find(m.table, m.hand[i]) != nullptr)
        {
            m.hintCard = static_cast<int>(i);
            m.hintSide = Side::Right;
            m.nextRewardHalved = true;
            return true;
        }
    }
    return false;
}

void Rules::exchange(Match &m, int index, std::set<std::string> &everDiscovered)
{
    if (m.over || m.defense.has_value() || m.hand.empty())
    {
        return;
    }
    if (m.air <= 0 || m.deck.empty())
    {
        // Out of air, or out of pool: being stuck now costs the turn with no
        // relief. That scarcity IS the tension the first prototype lacked
        // (D16).
        //
        // The empty pool used to return above, with the other impossible
        // states. It is not one of them: a player who cannot move and cannot
        // swap is STUCK, which is a turn, and returning early spent no turn,
        // gave the CPU no reply and left `passes` where it was. A match that
        // reached that state could not end by any route - going out needs an
        // empty hand and the stall limit needs turns to count. Measured on
        // seed 1 of KAIWA_GAME_SEED=20260906: frozen at deck=0, passes=6,
        // hand=4, chain=70, unchanged for 1800 turns until the test's bound
        // stopped it.
        ++m.passes;
        if (m.passes >= Match::kStallLimit)
        {
            finish(m, false);
            return;
        }
        cpuTurn(m, everDiscovered);
        return;
    }
    --m.air;
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    if (index < 0 || index >= static_cast<int>(m.hand.size()))
    {
        // No choice given: give up the least connected card.
        index = 0;
        for (int i = 1; i < static_cast<int>(m.hand.size()); ++i)
        {
            if (graph_.degree(m.hand[static_cast<std::size_t>(i)]) <
                graph_.degree(m.hand[static_cast<std::size_t>(index)]))
            {
                index = i;
            }
        }
    }
    // Classic dominoes: draw until playable, bounded by one pool cycle.
    // Each swap returns the previous card, so the pool never shrinks and
    // the loop provably ends. Simulation: this within-turn loop (not the
    // one-swap version) is what halves stalls and doubles wins.
    const std::size_t cycle = m.deck.size();
    for (std::size_t i = 0; i < cycle; ++i)
    {
        const std::size_t pick = nextRand() % m.deck.size();
        std::swap(m.hand[static_cast<std::size_t>(index)], m.deck[pick]);
        if (playerHasMove(m))
        {
            break;
        }
    }
    // The exchange is the whole turn, and a wordless one.
    ++m.passes;
    if (m.passes >= Match::kStallLimit)
    {
        finish(m, false);
        return;
    }
    cpuTurn(m, everDiscovered);
}

void Rules::cpuTurn(Match &m, std::set<std::string> &everDiscovered)
{
    if (m.over)
    {
        return;
    }
    m.cpuExchanged = false; // true only when THIS response is a stuck exchange
    // Tanuki (§49) plays the most common word it can see and never
    // brute-forces; under the CRUEL tactic (D20) it also plays to
    // NARROW the board: among its legal replies it prefers the one
    // whose card — the next table kanji — has the fewest partners in
    // this world. Squeeze play on public information: the degree of
    // every kanji is equally visible to both sides, so this is
    // tactics, not cheating. Its reveal still teaches (§48).
    struct Candidate
    {
        std::size_t card;
        Side side;
        const Edge *edge;
        int commonness; // higher = more common
        int narrowness; // degree of the kanji the table would become
    };
    std::vector<Candidate> legal;
    for (std::size_t i = 0; i < m.cpuHand.size(); ++i)
    {
        const int narrow = graph_.degree(m.cpuHand[i]);
        if (const Edge *e = graph_.find(m.cpuHand[i], m.table))
        {
            legal.push_back({i, Side::Left, e, 40 - baseScore(e->jlpt), narrow});
        }
        if (const Edge *e = graph_.find(m.table, m.cpuHand[i]))
        {
            legal.push_back({i, Side::Right, e, 40 - baseScore(e->jlpt), narrow});
        }
    }
    if (legal.empty())
    {
        // The CPU exchanges too: worst card out, draw until playable,
        // bounded by one pool cycle — the same rule the player plays by.
        m.cpuExchanged = true; // the shell tells the player Tanuki is stuck
        if (!m.deck.empty() && !m.cpuHand.empty())
        {
            std::size_t worst = 0;
            for (std::size_t i = 1; i < m.cpuHand.size(); ++i)
            {
                if (graph_.degree(m.cpuHand[i]) < graph_.degree(m.cpuHand[worst]))
                {
                    worst = i;
                }
            }
            const std::size_t cycle = m.deck.size();
            for (std::size_t i = 0; i < cycle; ++i)
            {
                const std::size_t pick = nextRand() % m.deck.size();
                std::swap(m.cpuHand[worst], m.deck[pick]);
                bool playable = false;
                for (const auto &card : m.cpuHand)
                {
                    if (graph_.find(card, m.table) != nullptr || graph_.find(m.table, card) != nullptr)
                    {
                        playable = true;
                        break;
                    }
                }
                if (playable)
                {
                    break;
                }
            }
        }
        ++m.passes;
        if (m.passes >= Match::kStallLimit)
        {
            finish(m, false);
        }
        return;
    }
    const bool cruel = m.tactic == Match::CpuTactic::Cruel;
    std::stable_sort(legal.begin(), legal.end(),
                     [cruel](const Candidate &a, const Candidate &b)
                     {
                         if (cruel && a.narrowness != b.narrowness)
                         {
                             return a.narrowness < b.narrowness; // squeeze first
                         }
                         return a.commonness > b.commonness;
                     });
    // A little humanity: among the top band, pick randomly.
    std::size_t band = 1;
    while (band < legal.size() && legal[band].commonness == legal[0].commonness &&
           (!cruel || legal[band].narrowness == legal[0].narrowness))
    {
        ++band;
    }
    const Candidate &pick = legal[nextRand() % band];

    const bool discovered = everDiscovered.insert(pick.edge->surface).second;
    PlayedWord word{pick.edge->surface, pick.edge->reading, pick.edge->meaning, 0, discovered, false};
    m.cpuScore += scoreWord(*pick.edge, 1.0f, discovered, false);
    m.chain.push_back(word);
    m.table = m.cpuHand[pick.card];
    m.cpuHand.erase(m.cpuHand.begin() + static_cast<long long>(pick.card));
    if (!m.deck.empty()) // the CPU refills by the same rule
    {
        m.cpuHand.push_back(drawAvoiding(m.deck, m.cpuHand));
    }
    m.passes = 0;
    if (m.cpuHand.empty())
    {
        finish(m, false);
    }
}

/// The weight a hand still carries: stroke counts, the pip value of the
/// cards you failed to place (§45 of the vision). Unknown kanji weigh a
/// middling 10 rather than nothing, so an unmeasured card is never free.
int Rules::handBurden(const std::vector<std::string> &hand) const
{
    int total = 0;
    for (const auto &card : hand)
    {
        const auto it = readings_.find(card);
        total += (it != readings_.end() && it->second.strokes > 0) ? it->second.strokes : 10;
    }
    return total;
}

void Rules::finish(Match &m, bool playerEmptied)
{
    m.over = true;
    if (playerEmptied)
    {
        // Going out pays the opponent's dead weight — the dominoes rule,
        // and the reason to dump heavy kanji rather than hoard them.
        m.goingOutBonus = handBurden(m.cpuHand);
        m.score += m.goingOutBonus;
        m.playerWon = m.score >= m.cpuScore;
        m.outcome = m.playerWon ? "You went out first!" : "You went out — but the score was theirs.";
    }
    else if (m.cpuHand.empty())
    {
        m.goingOutBonus = -handBurden(m.hand);
        m.cpuScore += -m.goingOutBonus;
        m.playerWon = m.score >= m.cpuScore;
        m.outcome = m.playerWon ? "They went out — the score was still yours." : "The opponent went out first.";
    }
    else
    {
        m.playerWon = m.score >= m.cpuScore;
        m.outcome =
            m.playerWon ? "The words ran dry — you led on score." : "The words ran dry — the opponent led on score.";
    }
}

} // namespace Kotoba::Jukugo
