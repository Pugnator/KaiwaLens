/**
 * @file kotoba_jukugo.cc
 * @brief Jukugo Dominoes match rules (PC prototype of the GDD's §58 MVP).
 */

#include "nihongo/kotoba_jukugo.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <functional>

namespace Kotoba::Jukugo
{
namespace
{
bool isKanji(char32_t c)
{
    return (c >= 0x3400 && c <= 0x9FFF) || (c >= 0xF900 && c <= 0xFAFF);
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
    if (jlpt == "N5") return 10;
    if (jlpt == "N4") return 14;
    if (jlpt == "N3") return 18;
    if (jlpt == "N2") return 24;
    if (jlpt == "N1") return 30;
    return 16;
}

Rules::Rules(Graph graph, std::map<std::string, KanjiReadings> readings, uint32_t seed)
    : graph_(std::move(graph)), readings_(std::move(readings)), rng_(seed == 0 ? 1 : seed)
{
}

uint32_t Rules::nextRand()
{
    // xorshift32: deterministic per seed, so a match can be replayed in a test.
    rng_ ^= rng_ << 13;
    rng_ ^= rng_ >> 17;
    rng_ ^= rng_ << 5;
    return rng_;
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
        if (mine == static_cast<int>(candidate.hand.size()) && theirs >= 4) // [H]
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

bool Rules::dealOnce(Match &m)
{
    m = Match{};

    // A start kanji of middling connectivity (§38): enough branches for
    // choice, not so many that every card is playable and nothing matters.
    std::vector<std::string> starts;
    for (const auto &[kanji, outs] : graph_.rightOf)
    {
        const int d = graph_.degree(kanji);
        if (d >= 3 && d <= 12)
        {
            starts.push_back(kanji);
        }
    }
    if (starts.empty())
    {
        for (const auto &[kanji, outs] : graph_.rightOf)
        {
            if (graph_.degree(kanji) >= 2)
            {
                starts.push_back(kanji);
            }
        }
    }
    if (starts.empty())
    {
        return false;
    }
    m.table = starts[nextRand() % starts.size()];

    // The connected region around it — cards are dealt from here so the
    // match is a possibility space, not a lottery (§37).
    std::vector<std::string> region;
    std::set<std::string> seen{m.table};
    std::vector<std::string> frontier{m.table};
    while (!frontier.empty() && region.size() < 40)
    {
        std::vector<std::string> next;
        for (const auto &k : frontier)
        {
            const auto push = [&](const std::string &n)
            {
                if (seen.insert(n).second)
                {
                    region.push_back(n);
                    next.push_back(n);
                }
            };
            if (const auto it = graph_.rightOf.find(k); it != graph_.rightOf.end())
            {
                for (const auto &n : it->second) push(n);
            }
            if (const auto it = graph_.leftOf.find(k); it != graph_.leftOf.end())
            {
                for (const auto &n : it->second) push(n);
            }
        }
        frontier = std::move(next);
    }
    if (region.size() < 8)
    {
        return false; // too sparse for two hands and a deck
    }

    // Openers: cards adjacent to the table kanji right now.
    std::vector<std::string> openers;
    if (const auto it = graph_.rightOf.find(m.table); it != graph_.rightOf.end())
    {
        openers.insert(openers.end(), it->second.begin(), it->second.end());
    }
    if (const auto it = graph_.leftOf.find(m.table); it != graph_.leftOf.end())
    {
        openers.insert(openers.end(), it->second.begin(), it->second.end());
    }

    const auto sample = [&](std::vector<std::string> &from) -> std::string
    {
        const std::size_t at = nextRand() % from.size();
        std::string k = from[at];
        from.erase(from.begin() + static_cast<long long>(at));
        return k;
    };

    // Hands: two guaranteed opening moves for the player, one for the CPU
    // (§38 — several legal openings, no pre-scripted route). The rest of
    // both hands and the deck come from the wider region: connected to the
    // NEIGHBOURHOOD, not necessarily to the current table — that gap is
    // where drawing, blocking and dead cards come from.
    std::vector<std::string> openPool = openers;
    while (m.hand.size() < 2 && !openPool.empty())
    {
        m.hand.push_back(sample(openPool));
    }
    while (m.cpuHand.size() < 1 && !openPool.empty())
    {
        m.cpuHand.push_back(sample(openPool));
    }

    std::vector<std::string> rest = region;
    // A small graph component may not fill two hands and a deck; the rest
    // of the pool tops it up. Those strays are the natural "dead cards" —
    // hard to place, exactly the hand-management pressure §31 wants.
    if (rest.size() < 24)
    {
        for (const auto &[kanji, outs] : graph_.rightOf)
        {
            if (!seen.contains(kanji))
            {
                rest.push_back(kanji);
                seen.insert(kanji);
            }
        }
        for (const auto &[kanji, ins] : graph_.leftOf)
        {
            if (!seen.contains(kanji))
            {
                rest.push_back(kanji);
                seen.insert(kanji);
            }
        }
    }
    std::erase_if(rest, [&](const std::string &k)
                  { return k == m.table ||
                           std::find(m.hand.begin(), m.hand.end(), k) != m.hand.end() ||
                           std::find(m.cpuHand.begin(), m.cpuHand.end(), k) != m.cpuHand.end(); });
    while (m.hand.size() < 7 && !rest.empty())
    {
        m.hand.push_back(sample(rest));
    }
    while (m.cpuHand.size() < 7 && !rest.empty())
    {
        m.cpuHand.push_back(sample(rest));
    }
    while (m.deck.size() < 10 && !rest.empty())
    {
        m.deck.push_back(sample(rest));
    }
    return m.hand.size() == 7 && m.cpuHand.size() == 7;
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
    return static_cast<int>(value + 0.5f);
}

Defense Rules::buildDefense(const std::string &left, const std::string &right,
                            int cardIndex, Side side) const
{
    Defense d;
    d.left = left;
    d.right = right;
    d.cardIndex = cardIndex;
    d.side = side;

    // Distractors are real readings of OTHER kanji in this match's world —
    // plausible kana, wrong kanji (§50 keeps harder distractors for later).
    std::vector<std::string> foreign;
    for (const auto &[kanji, r] : readings_)
    {
        if (kanji == left || kanji == right)
        {
            continue;
        }
        foreign.insert(foreign.end(), r.on.begin(), r.on.end());
        foreign.insert(foreign.end(), r.kun.begin(), r.kun.end());
    }

    // One stream for BOTH columns — a per-column copy would deal the same
    // distractors to each side. const method, so the member stays put.
    uint32_t rng = rng_ ^ 0x9E3779B9u;
    const auto roll = [&rng]() -> uint32_t
    {
        rng ^= rng << 13;
        rng ^= rng >> 17;
        rng ^= rng << 5;
        return rng;
    };
    const auto column = [&](const std::string &kanji, std::vector<std::string> &options,
                            std::vector<bool> &real)
    {
        std::vector<std::string> own;
        if (const auto it = readings_.find(kanji); it != readings_.end())
        {
            own = it->second.on; // compounds read on-yomi first (§13.2)
            own.insert(own.end(), it->second.kun.begin(), it->second.kun.end());
        }
        if (own.size() > 2)
        {
            own.resize(2); // two real slots keep guessing at 4×4 honest
        }
        for (const auto &r : own)
        {
            options.push_back(r);
            real.push_back(true);
        }
        std::size_t stuck = 0;
        while (options.size() < 4 && !foreign.empty() && stuck < 64)
        {
            const std::string &pick = foreign[roll() % foreign.size()];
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

MoveResult Rules::play(Match &m, int index, Side side, std::set<std::string> &everDiscovered)
{
    MoveResult result;
    if (m.over || m.defense.has_value() || index < 0 ||
        index >= static_cast<int>(m.hand.size()))
    {
        return result;
    }
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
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
            return result;
        }
        // A risk event, not a scolding (§12). No readings to quiz with →
        // the flat penalty applies directly and play continues.
        const bool leftKnown = readings_.contains(left) && !(readings_.at(left).on.empty() && readings_.at(left).kun.empty());
        const bool rightKnown = readings_.contains(right) && !(readings_.at(right).on.empty() && readings_.at(right).kun.empty());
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
    PlayedWord word{edge->surface, edge->reading, edge->meaning,
                    scoreWord(*edge, m.confidence, discovered, m.nextRewardHalved),
                    discovered, true};
    m.nextRewardHalved = false;
    m.hintCard = -1;
    m.score += word.points;
    m.chain.push_back(word);
    m.table = card;
    m.hand.erase(m.hand.begin() + index);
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
    const bool ok =
        leftPick >= 0 && leftPick < static_cast<int>(d.leftReal.size()) && d.leftReal[static_cast<std::size_t>(leftPick)] &&
        rightPick >= 0 && rightPick < static_cast<int>(d.rightReal.size()) && d.rightReal[static_cast<std::size_t>(rightPick)];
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
        std::string out;
        if (const auto it = readings_.find(kanji); it != readings_.end())
        {
            for (const auto &r : it->second.on)
            {
                out += out.empty() ? r : ("\xE3\x83\xBB" + r); // ・
            }
            for (const auto &r : it->second.kun)
            {
                out += out.empty() ? r : ("\xE3\x83\xBB" + r);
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

std::vector<std::string> Rules::possibilityTree(const Match &m, int maxDepth,
                                                std::size_t maxLines) const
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

void Rules::draw(Match &m, std::set<std::string> &everDiscovered)
{
    if (m.over || m.defense.has_value())
    {
        return;
    }
    m.verdict = Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    if (!m.deck.empty())
    {
        m.hand.push_back(m.deck.back());
        m.deck.pop_back();
        m.passes = 0;
    }
    else
    {
        ++m.passes;
        if (m.passes >= 2)
        {
            finish(m, false);
            return;
        }
    }
    cpuTurn(m, everDiscovered);
}

void Rules::cpuTurn(Match &m, std::set<std::string> &everDiscovered)
{
    if (m.over)
    {
        return;
    }
    // Tanuki (§49): plays the most common word it can see, never blocks,
    // never brute-forces. Its reveal teaches even when it wins (§48).
    struct Candidate
    {
        std::size_t card;
        Side side;
        const Edge *edge;
        int commonness; // higher = more common
    };
    std::vector<Candidate> legal;
    for (std::size_t i = 0; i < m.cpuHand.size(); ++i)
    {
        if (const Edge *e = graph_.find(m.cpuHand[i], m.table))
        {
            legal.push_back({i, Side::Left, e, 40 - baseScore(e->jlpt)});
        }
        if (const Edge *e = graph_.find(m.table, m.cpuHand[i]))
        {
            legal.push_back({i, Side::Right, e, 40 - baseScore(e->jlpt)});
        }
    }
    if (legal.empty())
    {
        if (!m.deck.empty())
        {
            m.cpuHand.push_back(m.deck.back());
            m.deck.pop_back();
        }
        else
        {
            ++m.passes;
            if (m.passes >= 2)
            {
                finish(m, false);
            }
        }
        return;
    }
    std::stable_sort(legal.begin(), legal.end(),
                     [](const Candidate &a, const Candidate &b) { return a.commonness > b.commonness; });
    // A little humanity: among the top band, pick randomly.
    std::size_t band = 1;
    while (band < legal.size() && legal[band].commonness == legal[0].commonness)
    {
        ++band;
    }
    const Candidate &pick = legal[nextRand() % band];

    const bool discovered = everDiscovered.insert(pick.edge->surface).second;
    PlayedWord word{pick.edge->surface, pick.edge->reading, pick.edge->meaning,
                    0, discovered, false};
    m.cpuScore += scoreWord(*pick.edge, 1.0f, discovered, false);
    m.chain.push_back(word);
    m.table = m.cpuHand[pick.card];
    m.cpuHand.erase(m.cpuHand.begin() + static_cast<long long>(pick.card));
    m.passes = 0;
    if (m.cpuHand.empty())
    {
        finish(m, false);
    }
}

void Rules::finish(Match &m, bool playerEmptied)
{
    m.over = true;
    if (playerEmptied)
    {
        m.playerWon = true;
        m.outcome = "You emptied your hand!";
    }
    else if (m.cpuHand.empty())
    {
        m.playerWon = false;
        m.outcome = "The opponent emptied theirs first.";
    }
    else
    {
        m.playerWon = m.score >= m.cpuScore;
        m.outcome = m.playerWon ? "No moves left — you led on score."
                                : "No moves left — the opponent led on score.";
    }
}

} // namespace Kotoba::Jukugo
