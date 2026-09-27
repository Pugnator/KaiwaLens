/**
 * @file kotoba_jukugo.hpp
 * @brief Jukugo Dominoes — the compound-chain card game (PC prototype).
 *
 * docs/jukugo_dominoes_current_game_design.md is the design source. This
 * module is the MVP slice of §58, built to answer one question: is the
 * cycle of choosing, risking, discovering and controlling the kanji chain
 * fun? Everything here is pure match logic over data handed in by the
 * engine — no database, no threads — so the rules are unit-testable and
 * the numbers are tunable in one place.
 *
 * Deliberately NOT here yet (§59): Crack/Forge, radical/reading/component
 * moves, Insight as a resource, CPU personalities beyond a frequency
 * bias, stroke burden. They only matter if the core loop proves fun.
 */
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace Kotoba::Jukugo
{

/** One playable two-kanji word: an edge of the compound graph. */
struct Edge
{
    std::string surface; ///< AB, exactly two kanji
    std::string reading;
    std::string meaning;
    std::string jlpt; ///< of the WORD ("N5".."N1", "" unknown)
};

/**
 * The compound graph over the current word pool. Nodes are kanji, edges
 * are real two-kanji words; direction matters (大学 ≠ 学大).
 */
struct Graph
{
    std::map<std::pair<std::string, std::string>, Edge> words; ///< (left,right) → word
    std::map<std::string, std::vector<std::string>> rightOf;   ///< A → every B with word AB
    std::map<std::string, std::vector<std::string>> leftOf;    ///< B → every A with word AB

    const Edge *find(const std::string &left, const std::string &right) const;
    /// Connectivity — the natural strength of a kanji (§7.7, §30).
    int degree(const std::string &kanji) const;
};

/** A minimal word view so the graph builder does not depend on the engine. */
struct PoolWord
{
    std::string surface;
    std::string reading;
    std::string meaning;
    std::string jlpt;
};

/** Two-kanji all-kanji surfaces become edges; everything else is ignored. */
Graph buildGraph(const std::vector<PoolWord> &pool);

/// Advance a shared xorshift32 state (deterministic per seed) — the one
/// generator every match module uses, so replays stay replayable.
uint32_t nextRand32(uint32_t &state);

/// Grow the D16 dense world: a start kanji of moderate degree, then
/// greedily the neighbour with the most INTERNAL edges, until @p worldSize
/// distinct kanji. Returns the start (the opening table kanji), or an
/// empty string when the graph cannot host a world. Shared by the versus
/// game and the solitaire (D23) so both play in the same kind of
/// neighbourhood.
std::string growDenseWorld(const Graph &graph, uint32_t &state, int worldSize, std::set<std::string> &world);

/** What a kanji card knows about itself: the readings the defense
 *  quizzes with (§13), and the meanings a hovered card teaches — your
 *  own cards' faces are free information; the hint economy prices
 *  compounds, not card faces. */
struct KanjiReadings
{
    std::vector<std::string> on;  ///< katakana, as KANJIDIC stores them
    std::vector<std::string> kun; ///< hiragana; okurigana after '.' stripped by the builder
    std::vector<std::string> meanings{};
    /// Stroke count — the pip value of this card. A hand left holding
    /// heavy kanji pays for them when the opponent goes out (§45 of the
    /// design vision, finally load-bearing).
    int strokes = 0;
    /// The kanji's immediate parts (KanjiVG), radical flagged — the raw
    /// material of Crack and Cut (D17): a dead card can be broken into a
    /// part that plays on. 晩 is dead; its 日 chains into 毎日.
    struct Part
    {
        std::string element;
        bool radical = false;
    };
    std::vector<Part> parts{};
    /// Cut's answer key (D17a): each radical-marked KanjiVG group is its
    /// own acceptable answer — naming EITHER of 去's radicals (厶
    /// traditionally, 土 by Nelson) exactly is knowledge, and unioning
    /// them once made the quiz unwinnable (a field .jkg log caught it).
    /// Ranked classical-first: [0] is the one a miss teaches. Empty when
    /// the corpus does not know; Cut is not offered then.
    struct RadicalAnswer
    {
        std::string element;
        std::vector<int> strokes; ///< 0-based ordinals, sorted
    };
    std::vector<RadicalAnswer> radicals{};
};

/** Which side of the table kanji a card is played to. Direction is part
 *  of the move (§9): Left forms card+table, Right forms table+card. */
enum class Side
{
    Left,
    Right
};

/** One link of the match chain — the history AND the vocabulary list (§11). */
struct PlayedWord
{
    std::string surface;
    std::string reading;
    std::string meaning;
    int points = 0;          ///< 0 for the CPU's words: its moves teach, not score
    bool discovered = false; ///< ✨NEW at the time it was played
    bool byPlayer = false;
};

/**
 * The risk event an invalid pair opens (§12–§14). Four readings per
 * column, independently picked; the defense succeeds when BOTH picks are
 * real readings of their kanji — "if this word existed, this is how it
 * would plausibly be read".
 */
struct Defense
{
    std::string left, right;               ///< the attempted pair, in word order
    std::vector<std::string> leftOptions;  ///< 4, shuffled
    std::vector<std::string> rightOptions; ///< 4, shuffled
    std::vector<bool> leftReal;
    std::vector<bool> rightReal;
    int cardIndex = -1; ///< hand slot the card came from
    Side side = Side::Left;
};

/** Everything a shell needs to draw one match. */
struct Match
{
    std::string table;                ///< current table kanji
    std::vector<std::string> hand;    ///< player cards
    std::vector<std::string> cpuHand; ///< hidden; shells show only the count
    /// The shared, RECYCLING pool (field redesign): exchanged cards return
    /// here, replacements leave it — it never empties. It holds the rest
    /// of the dealt world: good pairs and dull ones alike.
    std::vector<std::string> deck;
    std::vector<PlayedWord> chain;

    /// Air: exchanges left. Relief must be SCARCE or being stuck means
    /// nothing — the v1 field verdict was "click-click, you won" (D16).
    int air = 0;

    /// Hand size, re-measured under the v2 structure (refill + duplicate
    /// cards): 5 gives ~20 words a match at the lowest dead-turn rate and
    /// the most even win rate. The old measurement chose 4, but it was
    /// taken under rules where the hand was spent and never refilled.
    static constexpr int kHandSize = 5; // [H] tools/jukugo_hand_size_sim.py
    /// The dealt world, in DISTINCT kanji. The deck built from it is a
    /// multiset — hubs get copies (kDeckCopies), as in a domino set.
    static constexpr int kWorldSize = 36;      // [H]
    static constexpr int kDeckCopies = 3;      // [H] most copies one kanji earns
    static constexpr int kPartnersPerCopy = 3; // [H] partners buying a copy
    /// Exchanges per player per match. At zero, being stuck means passing.
    static constexpr int kAir = 3; // [H]
    /// Consecutive wordless turns (both sides exchanging) before the
    /// match ends on score.
    ///
    /// This used to say "the recycling pool never runs dry, so the old
    /// empty-deck pass rule cannot end anything". Only the first half is
    /// true of EXCHANGE, which swaps and keeps the pool's size. Playing a
    /// word draws without returning, so the pool drains at one card per
    /// word: measured 69 -> 0 by turn 200 of a real match. Ending is
    /// therefore this limit's job in practice, and going out is rare -
    /// T013's simulation put it at 0% of matches.
    static constexpr int kStallLimit = 8; // [H]

    // ── Tuning hypotheses (§15, §20, §32; all unplaytested) ──────────────
    float confidence = 1.2f; ///< score multiplier; the anti-brute-force economy
    static constexpr float kConfidenceCap = 1.5f;
    static constexpr float kConfidenceFloor = 0.6f;
    static constexpr float kConfidenceRecover = 0.05f;    ///< per valid word
    static constexpr float kPenaltyAccept = 0.20f;        ///< skip the defense
    static constexpr float kPenaltyFailedDefense = 0.25f; ///< bet lost

    int score = 0;
    int cpuScore = 0;
    bool nextRewardHalved = false; ///< the price of the "show a move" hint (§20)
    int hintCard = -1;             ///< revealed legal move, -1 = none
    Side hintSide = Side::Left;

    std::optional<Defense> defense; ///< an open risk event blocks other moves

    /// Every pair this match has proven NOT to be a word, as "AB"
    /// surfaces. Shells mark the placement (field feedback: an already
    /// -answered question must not look clickable), and the engine makes
    /// re-attempting one a no-op — the game never charges twice for the
    /// same question.
    std::set<std::string> triedWords;
    bool tried(const std::string &left, const std::string &right) const
    {
        return triedWords.contains(left + right);
    }

    /// How the LAST defense ended — the shells must announce it, because
    /// a silently shrinking multiplier reads as nothing happening (field
    /// feedback). Cleared by the next play, draw or opened defense.
    enum class DefenseVerdict
    {
        None,
        Defended, ///< both picks real: free
        Failed,   ///< the bet lost: full penalty
        Folded    ///< quiz skipped: flat penalty
    };
    DefenseVerdict verdict = DefenseVerdict::None;
    /// On Failed only: the real readings of both kanji ("学: ガク · 車:
    /// シャ・くるま") — the teaching the lost bet buys. Folding stays
    /// unrevealed on purpose: information must cost (§20 of the design).
    std::string verdictTruth;

    int passes = 0; ///< consecutive WORDLESS turns; kStallLimit ends on score
    bool over = false;
    bool playerWon = false;
    /// How the CPU fights (D20). Steady plays the most common word it
    /// sees; Cruel plays the reply that lands the table on the
    /// NARROWEST kanji — honest squeeze play on public information
    /// (degree is on the board for both sides). Field: "there should be
    /// some tactical at least opposition." [H] Cruel is the default
    /// until playtests price it.
    enum class CpuTactic
    {
        Steady,
        Cruel
    };
    CpuTactic tactic = CpuTactic::Cruel;
    /// The CPU's last response was a stuck exchange, not a word — the
    /// shell announces it (D18: the opponent's troubles are pressure
    /// too, if they can be seen). Cleared by every player action.
    bool cpuExchanged = false;
    std::string outcome; ///< one line for the result banner
    /// Points the going-out bonus moved (positive to you, negative to
    /// them): the weight of the loser's unplayed cards.
    int goingOutBonus = 0;

    /// The deal's playability certificate: one word sequence in which the
    /// whole starting hand could be chained out, found at deal time. The
    /// deal retries until a full-hand plan exists (field feedback: "10
    /// cards and one possible combination" is not a game). The CPU's
    /// interleaved plays can still bend the table off this path — the
    /// plan proves richness, it does not script the match.
    std::vector<std::string> plannedChain;
};

/// Build the option columns of one Reading Defense card for the pair
/// left+right — the D19/D19a rules in one place: only on'yomi real (kun
/// fallback for kun-only kanji), the kanji's own kun as the trap, all
/// options in one script. cardIndex/side stay at their defaults; the
/// caller records where the attempt came from. Shared by the versus game
/// and the solitaire (D23): one quiz, one set of rules.
Defense buildDefenseCard(const std::string &left, const std::string &right,
                         const std::map<std::string, KanjiReadings> &readings, uint32_t &state);

/** Result of one player action, for the shell's reveal panel. */
struct MoveResult
{
    bool valid = false; ///< a word was formed
    bool defenseOpened = false;
    /// The pair was already proven not-a-word this match, so NOTHING
    /// happened — no defense, no penalty (D5). Shells and the match log
    /// must not report a no-op as an event.
    bool repeated = false;
    PlayedWord word; ///< filled when valid
};

/**
 * The match rules. Owns no data source: the graph, the readings and the
 * random seed come from outside.
 */
class Rules
{
  public:
    Rules(Graph graph, std::map<std::string, KanjiReadings> readings, uint32_t seed);

    /// Deal a match: a connected region around a start kanji, hands that
    /// are guaranteed opening moves, a small deck (§37–§38).
    bool deal(Match &m);

    /// Play hand card @p index to @p side of the table. Valid → the word
    /// is chained and the CPU responds. Invalid → a Defense opens; the
    /// turn is NOT consumed — confidence is the economy (§15).
    MoveResult play(Match &m, int index, Side side, std::set<std::string> &everDiscovered);

    /// Resolve the open defense with one pick per column.
    /// @return true when both picks were real readings (§14.1).
    bool defend(Match &m, int leftPick, int rightPick, std::set<std::string> &everDiscovered);

    /// Skip the defense and take the flat confidence penalty (§14.3).
    void acceptPenalty(Match &m, std::set<std::string> &everDiscovered);

    /// Exchange (field redesign, replaces drawing): hand card @p index
    /// returns to the pool and random pool cards replace it, drawing
    /// until the hand is playable or the pool has cycled once — the
    /// classic dominoes draw-until-playable, measured to halve stalls
    /// (tools/jukugo_hand_size_sim.py, worldD vs world). Consumes the
    /// turn; the CPU responds. @p index < 0 exchanges the least
    /// connected card.
    void exchange(Match &m, int index, std::set<std::string> &everDiscovered);

    /// Reveal one legal move; the next successful word scores ×0.5 (§20).
    /// @return false when no legal move exists (drawing is the answer).
    bool hint(Match &m);

    /// What one crack or cut produced, for the shells and the log.
    struct BreakResult
    {
        bool happened = false;      ///< the card had parts and was broken
        bool wasCut = false;        ///< a Cut (chosen), not a Crack (random)
        bool correct = false;       ///< Cut only: the named strokes WERE a radical
        std::string broken;         ///< the kanji that was broken
        std::string gained;         ///< the part now in hand
        std::string radicalElement; ///< Cut only: the classical radical, so a miss teaches
        /// Cut only: what the player actually selected (normalized), so
        /// the match log can settle "but I picked exactly 土" disputes —
        /// which is how the unioned-key bug was caught, and could not be
        /// proven until this field existed.
        std::vector<int> namedStrokes;
    };

    /// CRACK (D17): break hand card @p index into a RANDOM immediate
    /// part, which replaces it. No knowledge asked, none rewarded.
    /// Consumes the turn. Refused (happened=false) when the kanji has no
    /// usable parts.
    BreakResult crack(Match &m, int index, std::set<std::string> &everDiscovered);

    /// CUT (D17, field design): the card's kanji is shown stroke by
    /// stroke and the player selects the strokes they believe form the
    /// RADICAL — seeing is not knowing. @p strokes are 0-based stroke
    /// ordinals; exactly the radical's stroke set → you keep the radical
    /// part; anything else → the kanji shatters and a random part
    /// replaces it, as a crack. One chance, consumes the turn. Refused
    /// when the corpus knows no radical strokes or no radical part for
    /// this kanji (canCut says so up front).
    BreakResult cut(Match &m, int index, const std::vector<int> &strokes, std::set<std::string> &everDiscovered);

    /// Whether Cut can be offered for this kanji at all: parts known, a
    /// radical part among them, and the radical's stroke set on file.
    bool canCut(const std::string &kanji) const;

    /// A card's parts for the Cut chooser (empty when unknown/unsplittable).
    const std::vector<KanjiReadings::Part> *partsOf(const std::string &kanji) const;

    /// True when the player has at least one legal compound right now.
    bool playerHasMove(const Match &m) const;

    /// The card's own face — readings and meanings — or nullptr when the
    /// dictionary had nothing for it.
    const KanjiReadings *readingsOf(const std::string &kanji) const
    {
        const auto it = readings_.find(kanji);
        return it == readings_.end() ? nullptr : &it->second;
    }

    /// The longest chain that could play @p hand out from @p table if the
    /// table only ever changed by these plays (bitmask DFS; hands are ≤8
    /// cards, so exhaustive). @p words receives the sequence when given.
    int longestChain(const std::string &table, const std::vector<std::string> &hand,
                     std::vector<std::string> *words = nullptr) const;

    /// The possibility tree from the current position, one indented line
    /// per node — the debug view of what the core prepared. Depth and
    /// line count are capped; deeper levels reuse only unplayed cards.
    std::vector<std::string> possibilityTree(const Match &m, int maxDepth = 3, std::size_t maxLines = 48) const;

    const Graph &graph() const
    {
        return graph_;
    }

  private:
    bool dealOnce(Match &m);
    void cpuTurn(Match &m, std::set<std::string> &everDiscovered);
    void applyInvalidPenalty(Match &m, float penalty, std::set<std::string> &everDiscovered);
    void finish(Match &m, bool playerEmptied);
    int handBurden(const std::vector<std::string> &hand) const;
    std::string drawAvoiding(std::vector<std::string> &deck, const std::vector<std::string> &hand);
    int scoreWord(const Edge &edge, float confidence, bool discovered, bool halved) const;
    Defense buildDefense(const std::string &left, const std::string &right, int cardIndex, Side side) const;

    Graph graph_;
    std::map<std::string, KanjiReadings> readings_;
    uint32_t rng_;
    uint32_t nextRand();
};

/** Word score before multipliers, from the word's JLPT level (§32–§33:
 *  usefulness first — rarity bounded, no dictionary curiosities). */
int baseScore(const std::string &jlpt);

} // namespace Kotoba::Jukugo
