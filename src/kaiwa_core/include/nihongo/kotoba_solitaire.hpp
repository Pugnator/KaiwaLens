/**
 * @file kotoba_solitaire.hpp
 * @brief Kanji Solitaire — the proof-of-game (D21 + D22).
 *
 * The D22 audit found the versus prototype had the inside of a game but
 * not the shape of one: an unreachable goal, weather for an opponent,
 * choices that barely diverged. The simulation then found that three
 * changes together produce a well-formed game at a classic difficulty —
 * solo + two-sided + no-opponent goes out in ~35% of matches, Klondike's
 * own territory (tools/jukugo_tile_sim.py):
 *
 *   TILES  a card carries TWO kanji, either playable, the whole tile
 *          spent — a real domino's two ends, which the one-kanji card
 *          never had (field: "one kanji on a face, the second can be on
 *          the back").
 *   SOLO   a face that is itself a JLPT word may be played ALONE, for
 *          less — the beginner's on-ramp (field: "single kanji words
 *          first"), and the move that makes going out reachable at all.
 *   ALONE  no opponent. The goal is crisp: EMPTY YOUR HAND before the
 *          chain dies. Every word played is played by the learner.
 *
 * What carries over untouched, per D22: the Reading Defense (the game's
 * best decision) and the knowledge-is-skill alignment. What is
 * deliberately absent: crack/cut (a dead-hand remedy that rescued 3% of
 * dead hands — solo plays do that job now), the CPU, and the bridge
 * payload (an experimental mode earns its Android port by being fun).
 *
 * Pure match logic over data handed in by the engine — no database, no
 * threads — like kotoba_jukugo, whose graph, readings, defense card and
 * world grower it shares.
 */
#pragma once

#include "nihongo/kotoba_jukugo.hpp"

namespace Kotoba::Solitaire
{

/** One two-sided tile: both kanji visible, either playable, spent whole. */
struct Tile
{
    std::string a;
    std::string b;
    const std::string &face(int which) const { return which == 0 ? a : b; }
};

/** Everything a shell needs to draw one solitaire match. */
struct Match
{
    std::string table;       ///< current table kanji
    std::vector<Tile> hand;  ///< the working set; refilled after each play
    std::vector<Tile> deck;  ///< face-down tiles; when it dries, the hand is all there is
    std::vector<Jukugo::PlayedWord> chain;

    /// Swaps left ("air" in the design log): exchange relief, scarce on
    /// purpose. Same allowance as the versus game (D16).
    int swaps = 0;

    static constexpr int kHandSize = Jukugo::Match::kHandSize;
    static constexpr int kSwaps = Jukugo::Match::kAir;
    static constexpr int kStallLimit = Jukugo::Match::kStallLimit; // [H]

    /// The same confidence economy as versus: exploration priced, not
    /// forbidden. Solo plays neither risk nor recover confidence — the
    /// recovery rewards compound knowledge, the on-ramp is just safe. [H]
    float confidence = 1.2f;

    int score = 0;
    bool nextRewardHalved = false;
    /// A revealed legal move: tile + face + side, or a solo play.
    int hintTile = -1;
    int hintFace = 0;
    Jukugo::Side hintSide = Jukugo::Side::Left;
    bool hintSolo = false;

    std::optional<Jukugo::Defense> defense; ///< an open risk event blocks other moves
    int pendingTile = -1; ///< where the attempted pair came from, while a defense is open
    int pendingFace = 0;

    std::set<std::string> triedWords;
    bool tried(const std::string &left, const std::string &right) const
    {
        return triedWords.contains(left + right);
    }

    Jukugo::Match::DefenseVerdict verdict = Jukugo::Match::DefenseVerdict::None;
    std::string verdictTruth;

    int passes = 0; ///< consecutive wordless turns; the chain dies at kStallLimit
    bool over = false;
    bool won = false;        ///< went out — the ONE way to win (D22: a goal you can fail)
    std::string outcome;     ///< one line for the result banner
    int soloPlays = 0;       ///< how much of the match rode the on-ramp
};

/**
 * The solitaire rules. Owns no data source: graph, readings, the solo
 * word list and the seed come from outside.
 */
class Rules
{
  public:
    /// @param soloWords kanji that are themselves words at the learner's
    ///        level: surface = the kanji, plus reading/meaning/jlpt for
    ///        the chain and the log.
    Rules(Jukugo::Graph graph, std::map<std::string, Jukugo::KanjiReadings> readings,
          std::map<std::string, Jukugo::PoolWord> soloWords, uint32_t seed);

    /// Deal: dense world (shared grower), multiset deck paired into
    /// tiles, a hand with no duplicate faces, and a certificate of at
    /// least two distinct opening plays (24 attempts, best kept). [H]
    bool deal(Match &m);

    /// Play @p face (0/1) of hand tile @p tile to @p side of the table.
    /// Valid → chained, tile spent, hand refilled. Invalid → a Defense
    /// opens. A proven non-word repeat is a no-op (D5).
    Jukugo::MoveResult play(Match &m, int tile, int face, Jukugo::Side side,
                            std::set<std::string> &everDiscovered);

    /// Play @p face of tile @p tile ALONE — legal only when that kanji is
    /// itself a word (the on-ramp). Scores half a compound's base. [H]
    Jukugo::MoveResult playSolo(Match &m, int tile, int face,
                                std::set<std::string> &everDiscovered);

    /// Resolve the open defense with one pick per column (shared card
    /// rules with versus: D19/D19a).
    bool defend(Match &m, int leftPick, int rightPick);
    void acceptPenalty(Match &m);

    /// Exchange tile @p tile (or the least connected when < 0): back to
    /// the deck, draw until a compound exists or the deck cycles. Costs a
    /// swap and a wordless turn; at zero swaps it is a bare pass — the
    /// clock ticks, nothing moves.
    void exchange(Match &m, int tile);

    /// Reveal one legal move — a compound first, a solo play if that is
    /// all there is. The next word scores ×0.5, once.
    bool hint(Match &m);

    bool hasCompound(const Match &m) const;
    /// Any legal play at all: compound or solo.
    bool hasAnyPlay(const Match &m) const;

    const Jukugo::KanjiReadings *readingsOf(const std::string &kanji) const;
    /// The word a face IS, when it is one — the on-ramp's legality check.
    const Jukugo::PoolWord *soloWordOf(const std::string &kanji) const;
    const Jukugo::Graph &graph() const { return graph_; }

  private:
    bool dealOnce(Match &m);
    int openingPlays(const Match &m) const;
    void spendTile(Match &m, int tile);
    void finish(Match &m, bool wentOut);
    uint32_t nextRand();

    Jukugo::Graph graph_;
    std::map<std::string, Jukugo::KanjiReadings> readings_;
    std::map<std::string, Jukugo::PoolWord> soloWords_;
    uint32_t rng_;
};

} // namespace Kotoba::Solitaire
