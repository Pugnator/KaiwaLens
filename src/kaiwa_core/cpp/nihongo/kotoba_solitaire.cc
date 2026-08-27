/**
 * @file kotoba_solitaire.cc
 * @brief Kanji Solitaire match rules (D21 + D22; see the header).
 */

#include "nihongo/kotoba_solitaire.hpp"

#include <algorithm>
#include <climits>

namespace Kotoba::Solitaire
{

using Jukugo::Defense;
using Jukugo::Edge;
using Jukugo::KanjiReadings;
using Jukugo::MoveResult;
using Jukugo::PlayedWord;
using Jukugo::PoolWord;
using Jukugo::Side;

namespace
{
/// The same value formula as the versus game, so a word is worth the
/// same wherever it is played.
int scoreCompound(const Edge &edge, float confidence, bool discovered, bool halved)
{
    float value = static_cast<float>(Jukugo::baseScore(edge.jlpt)) * confidence;
    if (discovered)
    {
        value *= 1.5f;
    }
    if (halved)
    {
        value *= 0.5f;
    }
    return static_cast<int>(value + 0.5f);
}

/// A solo word is the on-ramp, not the road: half a compound's base, so
/// the ladder always points upward. [H]
int scoreSolo(const PoolWord &word, float confidence, bool discovered, bool halved)
{
    float value = static_cast<float>(Jukugo::baseScore(word.jlpt)) * 0.5f * confidence;
    if (discovered)
    {
        value *= 1.5f;
    }
    if (halved)
    {
        value *= 0.5f;
    }
    return std::max(1, static_cast<int>(value + 0.5f));
}
} // namespace

Rules::Rules(Jukugo::Graph graph, std::map<std::string, KanjiReadings> readings,
             std::map<std::string, PoolWord> soloWords, uint32_t seed)
    : graph_(std::move(graph)), readings_(std::move(readings)), soloWords_(std::move(soloWords)),
      rng_(seed == 0 ? 1 : seed)
{
}

uint32_t Rules::nextRand()
{
    return Jukugo::nextRand32(rng_);
}

int Rules::openingPlays(const Match &m) const
{
    int plays = 0;
    for (const auto &tile : m.hand)
    {
        for (int face = 0; face < 2; ++face)
        {
            const std::string &k = tile.face(face);
            if (graph_.find(k, m.table) != nullptr || graph_.find(m.table, k) != nullptr)
            {
                ++plays;
            }
            if (soloWords_.contains(k))
            {
                ++plays;
            }
        }
    }
    return plays;
}

bool Rules::dealOnce(Match &m)
{
    m = Match{};

    std::set<std::string> world;
    m.table = Jukugo::growDenseWorld(graph_, rng_, Jukugo::Match::kWorldSize, world);
    if (m.table.empty() || static_cast<int>(world.size()) < Match::kHandSize * 2 + 3)
    {
        return false;
    }

    // The D16 multiset deck, then PAIRED into tiles: two kanji a card,
    // either playable, spent whole — the domino property the one-kanji
    // card never had (D21). An odd card falls off the end.
    std::vector<std::string> cards;
    for (const auto &k : world)
    {
        const int partners = [&]
        {
            int p = 0;
            for (const auto &w : world)
            {
                p += graph_.find(k, w) != nullptr ? 1 : 0;
                p += graph_.find(w, k) != nullptr ? 1 : 0;
            }
            return p;
        }();
        const int copies =
            1 + std::min(Jukugo::Match::kDeckCopies - 1, partners / Jukugo::Match::kPartnersPerCopy);
        for (int c = 0; c < copies; ++c)
        {
            cards.push_back(k);
        }
    }
    for (std::size_t i = cards.size(); i > 1; --i)
    {
        std::swap(cards[i - 1], cards[nextRand() % i]);
    }
    for (std::size_t i = 0; i + 1 < cards.size(); i += 2)
    {
        // No doubles: a 学|学 tile offers one option pretending to be
        // two. Swap the twin with the next differing card; when the
        // tail is all twins, the double falls off with the odd card.
        if (cards[i] == cards[i + 1])
        {
            bool fixed = false;
            for (std::size_t j = i + 2; j < cards.size(); ++j)
            {
                if (cards[j] != cards[i])
                {
                    std::swap(cards[i + 1], cards[j]);
                    fixed = true;
                    break;
                }
            }
            if (!fixed)
            {
                break;
            }
        }
        m.deck.push_back({cards[i], cards[i + 1]});
    }

    // Hand: no kanji appears twice across the hand's faces — a duplicate
    // face is dead weight there, exactly as in versus (D17).
    const auto handHolds = [&m](const std::string &k)
    {
        for (const auto &t : m.hand)
        {
            if (t.a == k || t.b == k)
            {
                return true;
            }
        }
        return false;
    };
    while (static_cast<int>(m.hand.size()) < Match::kHandSize && !m.deck.empty())
    {
        std::vector<std::size_t> fresh;
        for (std::size_t i = 0; i < m.deck.size(); ++i)
        {
            if (!handHolds(m.deck[i].a) && !handHolds(m.deck[i].b))
            {
                fresh.push_back(i);
            }
        }
        const std::size_t at = fresh.empty() ? (nextRand() % m.deck.size())
                                             : fresh[nextRand() % fresh.size()];
        m.hand.push_back(m.deck[at]);
        m.deck.erase(m.deck.begin() + static_cast<long long>(at));
    }
    m.swaps = Match::kSwaps;
    return true;
}

bool Rules::deal(Match &m)
{
    // The certificate here is lighter than versus (no full-hand plan):
    // at least two distinct opening plays, so the first turn is a CHOICE
    // rather than a corridor. [H]
    Match best;
    int bestQuality = -1;
    for (int attempt = 0; attempt < 24; ++attempt)
    {
        Match candidate;
        if (!dealOnce(candidate))
        {
            continue;
        }
        const int plays = openingPlays(candidate);
        if (plays >= 2)
        {
            m = std::move(candidate);
            return true;
        }
        if (plays > bestQuality)
        {
            bestQuality = plays;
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

void Rules::spendTile(Match &m, int tile)
{
    m.hand.erase(m.hand.begin() + tile);
    if (!m.deck.empty())
    {
        const auto handHolds = [&m](const std::string &k)
        {
            for (const auto &t : m.hand)
            {
                if (t.a == k || t.b == k)
                {
                    return true;
                }
            }
            return false;
        };
        std::vector<std::size_t> fresh;
        for (std::size_t i = 0; i < m.deck.size(); ++i)
        {
            if (!handHolds(m.deck[i].a) && !handHolds(m.deck[i].b))
            {
                fresh.push_back(i);
            }
        }
        const std::size_t at = fresh.empty() ? (nextRand() % m.deck.size())
                                             : fresh[nextRand() % fresh.size()];
        m.hand.push_back(m.deck[at]);
        m.deck.erase(m.deck.begin() + static_cast<long long>(at));
    }
}

void Rules::finish(Match &m, bool wentOut)
{
    m.over = true;
    m.won = wentOut;
    const int words = static_cast<int>(m.chain.size());
    if (wentOut)
    {
        m.outcome = "You went out - " + std::to_string(words) + " words, " +
                    std::to_string(m.score) + " points.";
    }
    else
    {
        // The loss must be legible as a loss (D22: a goal you can fail).
        m.outcome = "The chain died - " + std::to_string(words) + " words, " +
                    std::to_string(m.score) + " points.";
    }
}

MoveResult Rules::play(Match &m, int tile, int face, Side side, std::set<std::string> &everDiscovered)
{
    MoveResult result;
    if (m.over || m.defense.has_value() || tile < 0 || tile >= static_cast<int>(m.hand.size()) ||
        face < 0 || face > 1)
    {
        return result;
    }
    m.verdict = Jukugo::Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    const std::string card = m.hand[static_cast<std::size_t>(tile)].face(face);
    const std::string left = side == Side::Left ? card : m.table;
    const std::string right = side == Side::Left ? m.table : card;

    if (m.tried(left, right))
    {
        result.repeated = true; // an answered question is never charged twice (D5)
        return result;
    }

    const Edge *edge = graph_.find(left, right);
    if (edge == nullptr)
    {
        uint32_t state = rng_ ^ 0x9E3779B9u;
        Defense d = Jukugo::buildDefenseCard(left, right, readings_, state);
        d.cardIndex = tile;
        d.side = side;
        m.defense = std::move(d);
        m.pendingTile = tile;
        m.pendingFace = face;
        result.defenseOpened = true;
        return result;
    }

    const bool discovered = everDiscovered.insert(edge->surface).second;
    result.valid = true;
    result.word = PlayedWord{edge->surface, edge->reading, edge->meaning,
                             scoreCompound(*edge, m.confidence, discovered, m.nextRewardHalved),
                             discovered, true};
    m.nextRewardHalved = false;
    m.hintTile = -1;
    m.score += result.word.points;
    m.chain.push_back(result.word);
    m.table = card;
    m.confidence = std::min(Jukugo::Match::kConfidenceCap,
                            m.confidence + Jukugo::Match::kConfidenceRecover);
    m.passes = 0;
    spendTile(m, tile);
    if (m.hand.empty())
    {
        finish(m, true);
    }
    return result;
}

MoveResult Rules::playSolo(Match &m, int tile, int face, std::set<std::string> &everDiscovered)
{
    MoveResult result;
    if (m.over || m.defense.has_value() || tile < 0 || tile >= static_cast<int>(m.hand.size()) ||
        face < 0 || face > 1)
    {
        return result;
    }
    const std::string card = m.hand[static_cast<std::size_t>(tile)].face(face);
    const auto solo = soloWords_.find(card);
    if (solo == soloWords_.end())
    {
        return result; // not a word on its own; the shell should not offer this
    }
    m.verdict = Jukugo::Match::DefenseVerdict::None;
    m.verdictTruth.clear();

    const bool discovered = everDiscovered.insert(solo->second.surface).second;
    result.valid = true;
    result.word = PlayedWord{solo->second.surface, solo->second.reading, solo->second.meaning,
                             scoreSolo(solo->second, m.confidence, discovered, m.nextRewardHalved),
                             discovered, true};
    m.nextRewardHalved = false;
    m.hintTile = -1;
    m.score += result.word.points;
    m.chain.push_back(result.word);
    m.table = card; // a solo play still moves the chain — that is its power
    m.passes = 0;
    ++m.soloPlays;
    spendTile(m, tile);
    if (m.hand.empty())
    {
        finish(m, true);
    }
    return result;
}

bool Rules::defend(Match &m, int leftPick, int rightPick)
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
    m.pendingTile = -1;
    m.triedWords.insert(d.left + d.right); // proven not-a-word either way
    if (ok)
    {
        m.verdict = Jukugo::Match::DefenseVerdict::Defended;
        m.verdictTruth.clear();
        return true;
    }
    m.verdict = Jukugo::Match::DefenseVerdict::Failed;
    const auto realOf = [this](const std::string &kanji) -> std::string
    {
        std::string out;
        if (const auto it = readings_.find(kanji); it != readings_.end())
        {
            const auto &list = it->second.on.empty() ? it->second.kun : it->second.on;
            for (const auto &r : list)
            {
                out += out.empty() ? r : ("\xE3\x83\xBB" + r);
            }
        }
        return out.empty() ? "?" : out;
    };
    m.verdictTruth = d.left + ": " + realOf(d.left) + "   " + d.right + ": " + realOf(d.right);
    m.confidence =
        std::max(Jukugo::Match::kConfidenceFloor, m.confidence - Jukugo::Match::kPenaltyFailedDefense);
    return false;
}

void Rules::acceptPenalty(Match &m)
{
    if (!m.defense.has_value())
    {
        return;
    }
    const Defense d = *m.defense;
    m.defense.reset();
    m.pendingTile = -1;
    m.triedWords.insert(d.left + d.right);
    m.verdict = Jukugo::Match::DefenseVerdict::Folded;
    m.verdictTruth.clear(); // folding learns nothing on purpose
    m.confidence =
        std::max(Jukugo::Match::kConfidenceFloor, m.confidence - Jukugo::Match::kPenaltyAccept);
}

void Rules::exchange(Match &m, int tile)
{
    if (m.over || m.defense.has_value())
    {
        return;
    }
    m.verdict = Jukugo::Match::DefenseVerdict::None;
    m.verdictTruth.clear();
    if (m.swaps > 0 && !m.hand.empty() && !m.deck.empty())
    {
        --m.swaps;
        std::size_t out = 0;
        if (tile >= 0 && tile < static_cast<int>(m.hand.size()))
        {
            out = static_cast<std::size_t>(tile);
        }
        else
        {
            // The least connected tile: the sum of both faces' degrees.
            int worst = INT_MAX;
            for (std::size_t i = 0; i < m.hand.size(); ++i)
            {
                const int d = graph_.degree(m.hand[i].a) + graph_.degree(m.hand[i].b);
                if (d < worst)
                {
                    worst = d;
                    out = i;
                }
            }
        }
        // Draw until a compound exists — and when the deck HOLDS one,
        // find it (the jukugo loop already peeks by re-checking after
        // every swap; a small deck deserves the same guarantee instead
        // of a 50/50 on redrawing the tile just returned).
        m.deck.push_back(m.hand[out]);
        std::size_t pick = m.deck.size() - 1; // fall back to taking it right back
        bool found = false;
        for (std::size_t i = 0; i + 1 < m.deck.size(); ++i)
        {
            for (int face = 0; face < 2 && !found; ++face)
            {
                const std::string &k = m.deck[i].face(face);
                if (graph_.find(k, m.table) != nullptr || graph_.find(m.table, k) != nullptr)
                {
                    pick = i;
                    found = true;
                }
            }
            if (found)
            {
                break;
            }
        }
        if (!found && m.deck.size() > 1)
        {
            pick = nextRand() % (m.deck.size() - 1); // any OTHER tile: still a fresh draw
        }
        m.hand[out] = m.deck[pick];
        m.deck.erase(m.deck.begin() + static_cast<long long>(pick));
    }
    // With or without a swap, the clock ticks: an exchange is a wordless
    // turn, and a bare pass (no swaps left) is the clock and nothing else.
    ++m.passes;
    if (m.passes >= Match::kStallLimit)
    {
        finish(m, false);
    }
}

bool Rules::hint(Match &m)
{
    if (m.over || m.defense.has_value())
    {
        return false;
    }
    for (int tile = 0; tile < static_cast<int>(m.hand.size()); ++tile)
    {
        for (int face = 0; face < 2; ++face)
        {
            const std::string &k = m.hand[static_cast<std::size_t>(tile)].face(face);
            if (graph_.find(k, m.table) != nullptr)
            {
                m.hintTile = tile;
                m.hintFace = face;
                m.hintSide = Side::Left;
                m.hintSolo = false;
                if (!m.nextRewardHalved)
                {
                    m.nextRewardHalved = true;
                }
                return true;
            }
            if (graph_.find(m.table, k) != nullptr)
            {
                m.hintTile = tile;
                m.hintFace = face;
                m.hintSide = Side::Right;
                m.hintSolo = false;
                if (!m.nextRewardHalved)
                {
                    m.nextRewardHalved = true;
                }
                return true;
            }
        }
    }
    // No compound anywhere: the honest hint is the on-ramp itself.
    for (int tile = 0; tile < static_cast<int>(m.hand.size()); ++tile)
    {
        for (int face = 0; face < 2; ++face)
        {
            if (soloWords_.contains(m.hand[static_cast<std::size_t>(tile)].face(face)))
            {
                m.hintTile = tile;
                m.hintFace = face;
                m.hintSolo = true;
                if (!m.nextRewardHalved)
                {
                    m.nextRewardHalved = true;
                }
                return true;
            }
        }
    }
    return false;
}

bool Rules::hasCompound(const Match &m) const
{
    for (const auto &tile : m.hand)
    {
        for (int face = 0; face < 2; ++face)
        {
            const std::string &k = tile.face(face);
            if (graph_.find(k, m.table) != nullptr || graph_.find(m.table, k) != nullptr)
            {
                return true;
            }
        }
    }
    return false;
}

bool Rules::hasAnyPlay(const Match &m) const
{
    if (hasCompound(m))
    {
        return true;
    }
    for (const auto &tile : m.hand)
    {
        if (soloWords_.contains(tile.a) || soloWords_.contains(tile.b))
        {
            return true;
        }
    }
    return false;
}

const KanjiReadings *Rules::readingsOf(const std::string &kanji) const
{
    const auto it = readings_.find(kanji);
    return it == readings_.end() ? nullptr : &it->second;
}

const PoolWord *Rules::soloWordOf(const std::string &kanji) const
{
    const auto it = soloWords_.find(kanji);
    return it == soloWords_.end() ? nullptr : &it->second;
}

} // namespace Kotoba::Solitaire
