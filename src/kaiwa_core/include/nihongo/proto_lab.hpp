/**
 * @file proto_lab.hpp
 * @brief The prototype lab — five card games from GAME_RESEARCH, headless.
 *
 * These are experiments, not modes. GAME_RESEARCH/FINALISTS.md selected five
 * designs and listed, per design, the questions only players can answer. This
 * module exists to get those questions in front of a player in a terminal
 * before any of them costs an ImGui screen.
 *
 * Deliberately NOT here: scoring polish, special cards, animations, settings.
 * A prototype that gets polished stops being able to answer whether its core
 * loop works (GAME_RESEARCH/FINALISTS.md, and the brief that produced it).
 *
 * One rule is load-bearing rather than stylistic. `render()` MUST NOT list the
 * moves that are legal. LEARNING_GAME_ORACLE.md L6: if the interface filters
 * the hand down to playable cards, the machine has performed the retrieval and
 * the player has learned nothing. `legalCount()` exists for bots and for the
 * stall detector, and is not for display.
 */
#pragma once

#include "kaiwalens.hpp"
#include "nihongo/kotoba_jukugo.hpp"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace Search
{
class DictSearch;
}

namespace Kotoba::Proto
{

/// The five finalists. Names match GAME_RESEARCH/PROTOTYPES/.
enum class Game
{
    Scopa,  ///< P01 — capture from a shared layout; a failed play joins it
    GoFish, ///< P02 — ask by naming the compound you intend
    Trick,  ///< P03 — trick taking where the suit is a chosen ON reading
    Claim,  ///< P04 — simultaneous commitment to homophone slots
    Blind   ///< P05 — cooperative; you cannot see your own cards
};

KAIWA_API const char *gameName(Game g);

/// Split a two-kanji compound into its halves; {} when @p s is not exactly two
/// code points. Players type the WORD, not its parts, so every prototype that
/// takes a compound needs this.
KAIWA_API std::pair<std::string, std::string> splitCompound(const std::string &s);
KAIWA_API bool gameFromName(const std::string &name, Game &out);

/**
 * The world one match is played in: a dense compound neighbourhood plus the
 * facts needed to *teach* on a play — a captured word shows its reading and
 * meaning, which is the only feedback channel these prototypes have.
 */
struct KAIWA_API World
{
    Jukugo::Graph graph;
    std::map<std::string, Jukugo::KanjiReadings> readings;
    std::vector<std::string> kanji; ///< the world's cards, deterministic order

    /// Reading + meaning for a compound, for the "you captured 大学 (だいがく,
    /// university)" line. Empty when the corpus does not know.
    const Jukugo::Edge *word(const std::string &left, const std::string &right) const;
};

/**
 * Grow a world of @p size kanji from the corpus.
 *
 * @param maxFreqRank Keep only kanji at or under this frequency rank (0 = no
 *        filter). The simulation in GAME_RESEARCH/PAPER_PLAYTEST.md used 800;
 *        a looser filter makes decks of rarer kanji and a harder game.
 * @param targetDegree Thin the world until its average internal degree is at
 *        or under this (0 = do not thin). The underlying grower maximises
 *        density because it was built for the chain game; the capture games
 *        need moderation, or every play is legal and nothing is a decision.
 */
KAIWA_API bool buildWorld(Search::DictSearch &search, int size, int maxFreqRank, uint32_t seed, World &out,
                          std::string &err, int targetDegree = 0);

/**
 * One match, driven by typed commands.
 *
 * The same object serves a human at a terminal and a bot self-play run, so a
 * failure found by the bot is reproducible by the player with the same seed.
 */
class KAIWA_API Match
{
  public:
    virtual ~Match();

    virtual std::string rules() const = 0;

    /// What a player at the table can see. Never the list of legal moves.
    virtual std::string render() const = 0;

    /// Apply one typed command. On refusal, @p out says why — and for an
    /// illegal *word* it says what the truth is, because a refusal that
    /// teaches nothing spends the learner's attention for nothing (L6).
    virtual bool command(const std::string &line, std::string &out) = 0;

    /// A command this seat could legally issue, for bots and --auto.
    virtual std::string botCommand(int seat) const = 0;

    /// How many distinct legal moves the seat to act has. The stall detector
    /// and the decision-density metric both read this; it is not for display.
    virtual int legalCount() const = 0;

    virtual int seatToAct() const = 0;
    virtual int seats() const = 0;
    virtual bool over() const = 0;
    virtual std::string result() const = 0;

    /// Per-seat score, for self-play statistics.
    virtual std::vector<int> scores() const = 0;
};

/**
 * @param players  Total seats, including the human.
 * @param humanSeat Seat the terminal drives; -1 for full bot self-play.
 */
KAIWA_API std::unique_ptr<Match> makeMatch(Game g, const World &world, uint32_t seed, int players, int humanSeat);

/// Self-play statistics — what PAPER_PLAYTEST.md measures, now against the
/// real engine rather than a sketch of it.
struct KAIWA_API SelfPlayStats
{
    int games = 0;
    int turns = 0;
    int stalls = 0;     ///< a seat to act with no legal move and no fallback
    int noChoice = 0;   ///< turns where legalCount() <= 1
    int withChoice = 0; ///< turns where legalCount() >= 2
    double meanTurns = 0.0;
    std::vector<int> wins;   ///< per seat
    int draws = 0;           ///< games with no single top scorer
    std::vector<int> points; ///< total score per seat, summed over games
    std::string note;
};

KAIWA_API SelfPlayStats selfPlay(Game g, const World &world, int players, uint32_t seed0, int games);

} // namespace Kotoba::Proto
