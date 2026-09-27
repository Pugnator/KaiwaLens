/// @file proto_lab.cc
/// @brief Prototype lab: world building, the match factory, and self-play.

#include "nihongo/proto_lab.hpp"

#include "dict_search.hpp"
#include "logger/log.hpp"
#include "nihongo/unicode_convert.hpp"

#include <algorithm>
#include <cmath>
#include <set>

namespace Kotoba::Proto
{

const char *gameName(Game g)
{
    switch (g)
    {
    case Game::Scopa:
        return "scopa";
    case Game::GoFish:
        return "gofish";
    case Game::Trick:
        return "trick";
    case Game::Claim:
        return "claim";
    case Game::Blind:
        return "blind";
    }
    return "?";
}

bool gameFromName(const std::string &name, Game &out)
{
    for (const Game g : {Game::Scopa, Game::GoFish, Game::Trick, Game::Claim, Game::Blind})
    {
        if (name == gameName(g))
        {
            out = g;
            return true;
        }
    }
    return false;
}

std::pair<std::string, std::string> splitCompound(const std::string &s)
{
    std::vector<std::string> cps;
    for (std::size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char>(s[i]);
        const std::size_t n = c < 0x80 ? 1 : (c < 0xE0 ? 2 : (c < 0xF0 ? 3 : 4));
        cps.push_back(s.substr(i, n));
        i += n;
    }
    if (cps.size() != 2)
    {
        return {};
    }
    return {cps[0], cps[1]};
}

Match::~Match() = default;

const Jukugo::Edge *World::word(const std::string &left, const std::string &right) const
{
    return graph.find(left, right);
}

namespace
{

/// A single CJK ideograph, as a UTF-8 string, or empty.
bool isSingleKanji(const std::string &s)
{
    const auto cps = UnicodeConvert::detail::utf8ToUtf32(s);
    return cps.size() == 1 && cps[0] >= 0x4E00 && cps[0] <= 0x9FFF;
}

std::vector<std::string> splitKanji(const std::string &s)
{
    std::vector<std::string> out;
    for (const char32_t cp : UnicodeConvert::detail::utf8ToUtf32(s))
    {
        out.push_back(UnicodeConvert::toUTF8(std::u32string(1, cp)));
    }
    return out;
}

/// Internal degree of @p k within @p world (undirected: AB or BA counts).
int internalDegree(const Jukugo::Graph &g, const std::set<std::string> &world, const std::string &k)
{
    int n = 0;
    for (const std::string &o : world)
    {
        if (o != k && (g.find(k, o) || g.find(o, k)))
        {
            ++n;
        }
    }
    return n;
}

/// Shrink @p world to @p want kanji, dropping the best-connected first, until
/// the average internal degree is at or under @p target.
///
/// Dropping hubs rather than random members is the point: a hub is what makes
/// every play legal, and "every play is legal" is the same non-decision as
/// "no play is legal". @p keep is never dropped.
void thinToDegree(const Jukugo::Graph &g, std::set<std::string> &world, std::size_t want, int target,
                  const std::string &keep)
{
    const auto avgDegree = [&]
    {
        if (world.empty())
        {
            return 0.0;
        }
        double sum = 0;
        for (const auto &k : world)
        {
            sum += internalDegree(g, world, k);
        }
        return sum / static_cast<double>(world.size());
    };

    while (world.size() > want || (avgDegree() > target && world.size() > want / 2))
    {
        std::string worst;
        int worstDeg = -1;
        for (const auto &k : world)
        {
            if (k == keep)
            {
                continue;
            }
            const int d = internalDegree(g, world, k);
            if (d > worstDeg)
            {
                worstDeg = d;
                worst = k;
            }
        }
        if (worst.empty())
        {
            break;
        }
        world.erase(worst);
    }
    // A kanji that now connects to nothing is an unplayable card.
    for (auto it = world.begin(); it != world.end();)
    {
        it = (internalDegree(g, world, *it) == 0 && *it != keep) ? world.erase(it) : std::next(it);
    }
}

} // namespace

bool buildWorld(Search::DictSearch &search, int size, int maxFreqRank, uint32_t seed, World &out, std::string &err,
                int targetDegree)
{
    if (!search.jmdict || !search.kanjidict)
    {
        err = "dictionaries not available";
        return false;
    }

    // One bulk query rather than 60,000 small ones. Every distinct surface in
    // JMdict; the two-kanji ones are the edges of the compound graph.
    const std::vector<std::string> surfaces = search.jmdict->all_surface_forms();

    // Frequency gate. The whole corpus makes decks of kanji nobody has met,
    // which tests the deck builder rather than the player.
    const auto allowed = [&](const std::string &k) -> bool
    {
        if (maxFreqRank <= 0)
        {
            return true;
        }
        const uint32_t id = search.kanjidict->id_by_literal(k);
        if (id == 0)
        {
            return false;
        }
        const uint32_t f = search.kanjidict->freq_by_id(id);
        return f != 0 && f <= static_cast<uint32_t>(maxFreqRank);
    };

    std::map<std::string, bool> freqCache;
    const auto allowedCached = [&](const std::string &k)
    {
        auto it = freqCache.find(k);
        if (it == freqCache.end())
        {
            it = freqCache.emplace(k, allowed(k)).first;
        }
        return it->second;
    };

    // Pass 1 — the raw edge set, surfaces only. Readings and meanings are NOT
    // fetched here: that is one query per word over tens of thousands of words,
    // and only the few hundred inside the final world are ever shown.
    std::vector<Jukugo::PoolWord> pool;
    pool.reserve(4096);
    for (const std::string &s : surfaces)
    {
        const auto parts = splitKanji(s);
        if (parts.size() != 2 || !isSingleKanji(parts[0]) || !isSingleKanji(parts[1]))
        {
            continue;
        }
        if (!allowedCached(parts[0]) || !allowedCached(parts[1]))
        {
            continue;
        }
        pool.push_back({s, "", "", ""});
    }
    if (pool.size() < 50)
    {
        err = "too few two-kanji words after the frequency filter (" + std::to_string(pool.size()) + ")";
        return false;
    }

    const Jukugo::Graph wide = Jukugo::buildGraph(pool);

    // Pass 2 — grow a dense neighbourhood. The measured reason this matters is
    // in GAME_RESEARCH/SOURCE_MATRIX.md §4: compound out-degree has median 4
    // against a max of 420, so a world sampled at random is nearly edgeless.
    uint32_t state = seed ? seed : 1u;
    std::set<std::string> world;
    // Grow wide, then thin. growDenseWorld maximises internal density because
    // it was written for the chain game, where density fights dead turns. The
    // capture games want the opposite: at 48 kanji it returns ~700 compounds,
    // an average degree near 29, and at that density every hand captures
    // everything and nothing is a decision (self-play measured 98%).
    const int grow = targetDegree > 0 ? size * 2 : size;
    const std::string start = Jukugo::growDenseWorld(wide, state, grow, world);
    if (start.empty() || static_cast<int>(world.size()) < size / 2)
    {
        err = "could not grow a dense world of " + std::to_string(size) + " kanji";
        return false;
    }
    if (targetDegree > 0)
    {
        thinToDegree(wide, world, static_cast<std::size_t>(size), targetDegree, start);
    }

    // Pass 3 — the world's own graph, now with readings and meanings, because
    // these are the feedback the player gets when a word is revealed.
    std::vector<Jukugo::PoolWord> inner;
    for (const std::string &a : world)
    {
        for (const std::string &b : world)
        {
            if (a == b || wide.find(a, b) == nullptr)
            {
                continue;
            }
            const std::string surface = a + b;
            Jukugo::PoolWord w{surface, "", "", ""};
            const auto ids = search.jmdict->id_by_kanji(surface);
            if (!ids.empty())
            {
                const auto rd = search.jmdict->reading_by_id(ids.front());
                if (!rd.empty())
                {
                    w.reading = rd.front();
                }
                const auto gl = search.jmdict->gloss_by_id(ids.front());
                if (!gl.empty())
                {
                    w.meaning = gl.front();
                }
            }
            inner.push_back(std::move(w));
        }
    }

    out.graph = Jukugo::buildGraph(inner);
    out.kanji.assign(world.begin(), world.end());

    // Per-kanji facts. The trick prototype needs ON readings to have a suit at
    // all; the others use them only to teach.
    out.readings.clear();
    for (const std::string &k : out.kanji)
    {
        Jukugo::KanjiReadings r;
        const uint32_t id = search.kanjidict->id_by_literal(k);
        if (id != 0)
        {
            r.on = search.kanjidict->on_by_id(id);
            r.kun = search.kanjidict->kun_by_id(id);
            r.meanings = search.kanjidict->meaning_by_id(id);
            r.strokes = static_cast<int>(search.kanjidict->stroke_number_by_id(id));
        }
        out.readings.emplace(k, std::move(r));
    }

    LOG_INFO("proto: world of {} kanji, {} compounds (start {})\n", out.kanji.size(), out.graph.words.size(), start);
    return true;
}

// Per-game factories, defined in their own translation units.
std::unique_ptr<Match> makeScopa(const World &, uint32_t, int, int);
std::unique_ptr<Match> makeGoFish(const World &, uint32_t, int, int);
std::unique_ptr<Match> makeTrick(const World &, uint32_t, int, int);
std::unique_ptr<Match> makeClaim(const World &, uint32_t, int, int);
std::unique_ptr<Match> makeBlind(const World &, uint32_t, int, int);

std::unique_ptr<Match> makeMatch(Game g, const World &world, uint32_t seed, int players, int humanSeat)
{
    switch (g)
    {
    case Game::Scopa:
        return makeScopa(world, seed, players, humanSeat);
    case Game::GoFish:
        return makeGoFish(world, seed, players, humanSeat);
    case Game::Trick:
        return makeTrick(world, seed, players, humanSeat);
    case Game::Claim:
        return makeClaim(world, seed, players, humanSeat);
    case Game::Blind:
        return makeBlind(world, seed, players, humanSeat);
    }
    return nullptr;
}

SelfPlayStats selfPlay(Game g, const World &world, int players, uint32_t seed0, int games)
{
    SelfPlayStats st;
    st.wins.assign(static_cast<std::size_t>(players), 0);
    st.points.assign(static_cast<std::size_t>(players), 0);
    for (int i = 0; i < games; ++i)
    {
        auto m = makeMatch(g, world, seed0 + static_cast<uint32_t>(i), players, -1);
        if (!m)
        {
            st.note = "no such game";
            return st;
        }
        int guard = 0;
        while (!m->over() && guard < 4000)
        {
            ++guard;
            const int seat = m->seatToAct();
            const int n = m->legalCount();
            (n >= 2 ? st.withChoice : st.noChoice) += 1;
            const std::string cmd = m->botCommand(seat);
            if (cmd.empty())
            {
                st.stalls++;
                break;
            }
            std::string out;
            if (!m->command(cmd, out))
            {
                // A bot that proposes an illegal move is an engine bug, not a
                // game outcome; surface it rather than looping.
                st.stalls++;
                st.note = "bot proposed an illegal command: " + cmd + " (" + out + ")";
                break;
            }
            st.turns++;
        }
        st.games++;
        const auto sc = m->scores();
        for (std::size_t s = 0; s < sc.size() && s < st.points.size(); ++s)
        {
            st.points[s] += sc[s]; //-V1026
        }
        if (!sc.empty())
        {
            // Ties are counted as ties, not as a win for the lowest seat.
            // max_element returns the FIRST maximum, which reported seat 0
            // winning 300 of 300 in a COOPERATIVE game where every seat
            // scores the same — an artifact that would have been read as a
            // catastrophic first-player advantage.
            const int best = *std::max_element(sc.begin(), sc.end());
            const auto winners = static_cast<int>(std::count(sc.begin(), sc.end(), best));
            if (winners > 1)
            {
                st.draws++;
            }
            else
            {
                const auto idx =
                    static_cast<std::size_t>(std::distance(sc.begin(), std::find(sc.begin(), sc.end(), best)));
                if (idx < st.wins.size())
                {
                    st.wins[idx]++;
                }
            }
        }
    }
    st.meanTurns = st.games ? static_cast<double>(st.turns) / st.games : 0.0;
    return st;
}

} // namespace Kotoba::Proto
