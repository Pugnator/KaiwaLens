/**
 * @file kotoba_chain_puzzle.hpp
 * @brief The Chain Puzzle — a problem you can see (D24).
 *
 * The field verdict on the solitaire was exact: *"there is no Klondike
 * design. We need to design a puzzle that has to be solved."* Klondike
 * holds attention through STRUCTURE, not odds — the whole problem is
 * visible, blockers are legible, plans span many moves. A hand of five
 * over an invisible deck had none of that: draws to survive, nothing to
 * untangle.
 *
 * So: a start kanji and N face-up tiles. Arrange ALL of them into one
 * unbroken chain, every link a real two-kanji word with the current end,
 * either direction. Generated FROM a solution walk, so solvability is a
 * construction guarantee rather than a search hope — and measured on the
 * real corpus, the solution is UNIQUE in ~80–97% of puzzles, which is
 * what makes it a puzzle rather than a sandbox.
 *
 * What is deliberately absent: decks, hands, refills, swaps, and the
 * clock. All of it was luck management. A puzzle ends solved or
 * abandoned, and it can always be retreated from (undo) — a puzzle
 * without retreat is a trap.
 *
 * Pure logic over data handed in by the engine — no database, no
 * threads — sharing the compound graph with the other modes.
 */
#pragma once

#include "nihongo/kotoba_jukugo.hpp"

namespace Kotoba::ChainPuzzle
{

/** One tile in the tray: a kanji, face-up from the first move. */
struct Tile
{
    std::string kanji;
    bool placed = false; ///< already used in the chain being built
    /// True when the generator knows this tile belongs to no solution —
    /// a decoy. NEVER serialized to a shell: that would answer the
    /// puzzle (the answer-key rule, D-series).
    bool decoy = false;
};

/** One placed link: the word formed and what it taught. */
struct Link
{
    std::string surface;
    std::string reading;
    std::string meaning;
    std::string jlpt;
    int tile = -1;        ///< tray index spent
    bool discovered = false; ///< ✨NEW at the time it was placed
};

/** Everything a shell needs to draw one puzzle. */
struct Puzzle
{
    std::string start;              ///< the anchor kanji, never spent
    std::vector<Tile> tray;         ///< every tile, face-up
    std::vector<Link> chain;        ///< what has been built so far
    std::string end;                ///< current chain end (start, then last placed)

    /// Tiles that must be placed to solve it (tray minus decoys).
    int required = 0;

    /// Every pair proven not-a-word in THIS puzzle, as "AB". A mistake
    /// is remembered and never charged twice (D5 carries over), and the
    /// shell marks it dead rather than letting it look clickable.
    std::set<std::string> triedWords;
    bool tried(const std::string &left, const std::string &right) const
    {
        return triedWords.contains(left + right);
    }

    int moves = 0;      ///< placements + wrong attempts; par is `required`
    int mistakes = 0;   ///< wrong attempts alone
    bool solved = false;

    /// Puzzle identity, so a daily puzzle is the same for everyone and a
    /// good one can be replayed or reported.
    uint32_t seed = 0;
    int length = 0;     ///< the generated solution's length
};

/** What one placement attempt did. */
struct PlaceResult
{
    bool placed = false;
    bool repeated = false; ///< this pair was already proven wrong: a no-op
    bool solvedNow = false;
    Link link;             ///< filled when placed
};

/**
 * Puzzle generation and solving rules. Owns no data source: the graph,
 * the readings and the seed come from outside.
 */
class Rules
{
  public:
    Rules(Jukugo::Graph graph, uint32_t seed);

    /// Generate a puzzle of @p length links with @p decoys extra tiles
    /// that belong to no solution. Walks a real chain first, then hands
    /// its kanji over shuffled — so a solution provably exists.
    /// @param levelFloor prefer words at or below this JLPT difficulty
    ///        (5 = N5 easiest); 0 to ignore level.
    /// @return false when the graph cannot host such a chain.
    bool generate(Puzzle &p, int length, int decoys, int levelFloor);

    /// Place tray tile @p tile onto the chain's current end.
    /// Order is decided by the WORD: whichever direction is real wins;
    /// when both are (rare), the tile leads. A pair already proven wrong
    /// is a no-op, not a second penalty.
    PlaceResult place(Puzzle &p, int tile, std::set<std::string> &everDiscovered);

    /// Retract the last placed link — a puzzle must allow retreat.
    /// @return false when the chain is empty.
    bool undo(Puzzle &p);

    /// Start over without regenerating: every tile back to the tray,
    /// mistakes and moves kept (the record of what it cost).
    void reset(Puzzle &p);

    /// One tile that can legally follow the current end, or -1. Costs
    /// nothing here — a puzzle's price is the move count, not a currency.
    int hint(const Puzzle &p) const;

    /// How many distinct orderings of the REQUIRED tiles solve the
    /// puzzle from its current end, capped at @p cap. 1 means the
    /// remaining path is forced.
    int solutionCount(const Puzzle &p, int cap = 20) const;

    const Jukugo::Graph &graph() const { return graph_; }

  private:
    /// A random walk of @p length links with no repeated kanji.
    std::vector<std::string> walk(int length, int levelFloor);
    uint32_t nextRand();

    Jukugo::Graph graph_;
    uint32_t rng_;
};

} // namespace Kotoba::ChainPuzzle
