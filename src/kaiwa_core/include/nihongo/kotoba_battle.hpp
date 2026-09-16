/**
 * @file kotoba_battle.hpp
 * @brief Public API for ことばバトル – Anki-Driven Japanese Word Game.
 *
 * Game engine running in kaiwa_core (no ImGui dependency). Manages game state,
 * word pool, scoring, and persistence. The ImGui draw function in kaiwa_app is
 * a pure view that reads state and calls methods.
 */

#pragma once

#include <nihongo/anki/ac_types.h>
#include <nihongo/kotoba_jukugo.hpp>
#include <nihongo/kotoba_solitaire.hpp>
#include <nihongo/kotoba_chain_puzzle.hpp>
#include <nihongo/word_similarity.hpp>
#include <nihongo/kotoba_homophone_duel.hpp>
#include <nihongo/kotoba_antonym.hpp>
#include <nihongo/review_scheduler.hpp>
#include <atomic>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace Search
{
class DictSearch;
}

#ifdef _WIN32
#ifdef KAIWA_CORE_EXPORTS
#define KB_API __declspec(dllexport)
#else
#define KB_API __declspec(dllimport)
#endif
#else
#define KB_API __attribute__((visibility("default")))
#endif

namespace Kotoba
{

/* ══════════════════════════════ Enums ═══════════════════════════════════ */

enum class GameMode
{
    Classic,
    MeaningClue,
    KanjiReveal,
    Crossword,
    KanjiDuel,
    KanjiForge,
    SentenceBuilder,
    PatternHunt, ///< Blank the grammar pattern, four book patterns compete (#353).
    Gairaigo,    ///< Pick the native word a katakana loanword stands for (#364).
    Cloze,       ///< Your own looked-up word, recalled back into a sentence (#368).
    /// The compound-chain card game vs the CPU — PC prototype of
    /// docs/jukugo_dominoes_current_game_design.md, MVP scope (§58).
    JukugoDominoes,
    /// The proof-of-game (D21+D22): two-sided tiles, solo-word plays,
    /// no opponent — empty your hand before the chain dies. ~35%
    /// winnable in simulation, Klondike's own territory.
    KanjiSolitaire,
    /// A problem you can SEE (D24): every tile face-up, arrange them
    /// all into one compound chain. Generated from a solution, so it is
    /// always solvable — and usually only one way.
    ChainPuzzle,
    /// "Sounds the Same" (spec 021, US1): a reading and a gloss; pick the
    /// word actually written that way among its real same-sound rivals.
    HomophoneDuel,
    /// "Opposites" (spec 021, US2): pick the dictionary-recorded antonym.
    Antonym
};
enum class GameState
{
    Menu,
    Loading,
    Playing,
    RoundResult,
    Dashboard
};
enum class CharFeedback
{
    Correct,
    WrongPosition,
    NotInWord,
    Empty
};
enum class RoundOutcome
{
    InProgress,
    Win,
    Loss,
    Abandoned
};
enum class WordSource
{
    Anki,
    Dictionary,
    Curriculum ///< The learner's books — dicts/curriculum packs (#353).
};
enum class PartOfSpeech
{
    All,
    Nouns,
    Verbs,
    Adjectives,
    Adverbs
};

/* ═══════════════════════════ Data Structs ═══════════════════════════════ */

struct GuessResult
{
    std::string guess;
    std::vector<CharFeedback> feedback;
    bool isCorrect = false;
};

struct GameWord
{
    std::string surface;   // Kanji form
    std::string reading;   // Kana reading (canonical answer)
    std::string meaning;   // English definition
    std::string exampleJa; // Example sentence (JP)
    std::string exampleEn; // Example sentence (EN)
    std::string jlptLevel; // "N1"–"N5" or empty
    std::string source;    // "anki" or "jlpt"
    int64_t sourceId = 0;  // Anki note ID or JLPT word ID
    int charCount = 0;     // Number of kana characters
    /// JMdict entry this word was built from; 0 for words with no dictionary
    /// identity (Anki-sourced). Relationship lookups - homophones, antonyms,
    /// synonyms, resemblance - hang off this, so a word without it can be a
    /// TARGET where it already is, but never a wrong answer (spec 021).
    uint32_t entryId = 0;
    /// Coarse kind of word from POS (research R4). Empty means unknown, and an
    /// unknown kind is never offered as a distractor: "same kind" cannot be
    /// established for it.
    Nihongo::WordKinds kinds;
};

struct PlayerProfile
{
    int totalGames = 0;
    int totalWins = 0;
    int totalLosses = 0;
    int currentStreak = 0;
    int bestStreak = 0;
    int totalXp = 0;
    int level = 1;
    int dailyStreak = 0;
    int bestDailyStreak = 0;
    std::string lastDailyDate;
};

struct Badge
{
    std::string id;
    std::string name;
    std::string description;
    bool unlocked = false;
    std::string unlockedAt;
};

struct WordPerformance
{
    /// JMdict entry this row is about. 0 means "no dictionary identity" -
    /// an Anki-sourced word, or a row written before schema 5 - and those
    /// are still told apart by their reading. See the migration note in
    /// kotoba_store.cc for why the key moved here.
    std::uint32_t entryId = 0;
    std::string reading;
    std::string surface;
    int timesShown = 0;
    int timesCorrect = 0;
    int timesFailed = 0;
    float avgAttempts = 0.0f;
    std::string lastShown;
    float weightBoost = 1.0f;
};

/* ════════════════════════ KotobaBattle Engine ═══════════════════════════ */

class KB_API KotobaBattle
{
  public:
    /* ── Lifecycle ── */
    static KotobaBattle &get();
    bool init(AcHandle ankiCtx, Search::DictSearch *sharedDict = nullptr);
    void shutdown();

    /* ── Game Flow ── */
    bool startRound(GameMode mode);
    RoundOutcome submitGuess(const std::string &kanaGuess);
    void skipRound();
    void returnToMenu();
    bool nextRound();
    bool startDailyChallenge();

    /* ── State Queries ── */
    GameState getState() const;
    GameMode getMode() const;
    int getTargetLength() const;
    int getAttempt() const;
    int getMaxAttempts() const;
    const std::vector<GuessResult> &getGuessHistory() const;
    const GameWord &getTargetWord() const;
    bool isBossRound() const;
    bool isDailyAvailable() const;

    /* ── Scoring & Profile ── */
    const PlayerProfile &getProfile() const;
    const std::vector<Badge> &getBadges() const;
    WordPerformance getWordStats(const std::string &reading) const;
    const std::string &getLastError() const;
    int getLastRoundPoints() const;
    /// How the last round ended; InProgress until one has (Win, Loss, or
    /// Abandoned — the last is a reveal, which no result screen may scold
    /// as a wrong answer.
    RoundOutcome getLastRoundOutcome() const;
    const std::string &getWordPoolSource() const;
    float getVocabCoverage() const;
    int getWordPoolSize() const;
    void evaluateBadges();
    std::vector<std::string> getDailyCompletedDates() const;

    /* ── Meaning Clue Mode ── */
    const std::string &getMeaningClue() const;

    /* ── Kanji Reveal Mode ── */
    std::string getRevealedKanji() const;
    int getRevealCount() const;

    /* ── Crossword Mode ── */
    bool isCrosswordMode() const;
    int getCrosswordWidth() const;
    int getCrosswordHeight() const;
    const std::string &getCrosswordCell(int row, int col) const;
    const std::string &getCrosswordUserInput(int row, int col) const;
    void setCrosswordUserInput(int row, int col, std::string_view ch);
    bool checkCrosswordComplete();
    int getCrosswordPlacementCount() const;
    struct CrosswordClue
    {
        int index = 0;
        std::string direction; // "Across" or "Down"
        std::string clue;
        int row = 0;
        int col = 0;
        int length = 0; // Number of kana characters
    };
    std::vector<CrosswordClue> getCrosswordClues() const;

    /* ── Kanji Duel Mode (#350) ── */
    bool isKanjiDuelMode() const;
    /// The question: a meaning or a reading of exactly one of the choices.
    const std::string &getKanjiDuelPrompt() const;
    /// "meaning" or "reading" — the UI labels the prompt with it.
    const char *getKanjiDuelPromptKindName() const;
    /// Codepoints of the choices, in display order. Render with the stroke
    /// widget; the pool guarantees every one of them is KanjiVG-drawable.
    std::vector<uint32_t> getKanjiDuelChoices() const;
    int getKanjiDuelCorrectIndex() const;
    int getKanjiDuelChosenIndex() const;
    const std::string &getKanjiDuelTargetLiteral() const;
    /// One choice ends the round: Win on the correct kanji, Loss otherwise.
    /// Scoring, streaks, XP and badges flow through the same completeRound
    /// path as every other mode.
    bool submitKanjiDuelChoice(int index);
    /// What the duel asks for: 0 = mixed, 1 = meanings only, 2 = readings
    /// only. Takes effect from the next round. Kanji Forge honours the same
    /// selection — it is the same question asked of a different skill.
    void setKanjiDuelPromptSelection(int selection);
    int getKanjiDuelPromptSelection() const;

    /// Full mini-card for the kanji the round was about, for the result
    /// screens of both kanji games: all readings (kun / on) and the first
    /// few meanings. The quiz shows one prompt; the result teaches the rest.
    const std::string &getKanjiResultReadings() const;
    const std::string &getKanjiResultMeanings() const;

    /* ── Kanji Forge Mode (#352) ── */
    bool isKanjiForgeMode() const;
    const std::string &getKanjiForgePrompt() const;
    const char *getKanjiForgePromptKindName() const;
    /// The structural hint: the answer's slot layout, e.g. "left + right".
    const std::string &getKanjiForgeSlotSummary() const;
    /// Tray pieces in display order: codepoint for the stroke widget plus
    /// the element text as a fallback label.
    struct ForgePieceView
    {
        uint32_t codepoint = 0;
        std::string element;
    };
    std::vector<ForgePieceView> getKanjiForgeTray() const;
    std::size_t getKanjiForgeAnswerSize() const;
    const std::string &getKanjiForgeTargetLiteral() const;
    /// Indices of the answer pieces within the tray — for the result screen,
    /// never the quiz.
    std::vector<int> getKanjiForgeAnswerIndices() const;
    /// Submit the picked tray indices; ends the round through the same
    /// completeRound path as every other mode.
    bool submitKanjiForgeSelection(const std::vector<int> &selectedIndices);

    /* ── Forge Place mode (#352) ── */
    /// 0 = Pick (choose the pieces), 1 = Place (assign pieces to slots).
    /// Forge screen mode (#352): 0 = pick the pieces, 1 = place each into
    /// its slot, 2 = recall — the target is flashed first, then rebuilt
    /// from memory. Pure presentation; rounds and scoring are identical.
    void setKanjiForgeScreenMode(int mode);
    int getKanjiForgeScreenMode() const;
    /// The layout slots in canonical order ("left", "right", ...). The
    /// skeleton the Place UI draws; the matching elements are the answer
    /// key and are deliberately NOT exposed.
    std::vector<std::string> getKanjiForgeSlots() const;
    /// Submit a Place assignment: slotToTray[i] = tray index put in slot i.
    /// 語 as 言(left)+吾(right) wins; 吾(left)+言(right) loses — the
    /// reversal Place mode exists to catch.
    bool submitKanjiForgePlacement(const std::vector<int> &slotToTray);

    /* ── Jukugo Dominoes (prototype; design doc is the spec) ── */
    bool isJukugoMode() const;
    /// The whole match the shell draws from; nullptr outside the mode.
    const Kotoba::Jukugo::Match *getJukugoMatch() const;
    /// Play hand card @p index to the left/right of the table kanji.
    Kotoba::Jukugo::MoveResult jukugoPlay(int index, bool leftSide);
    /// Resolve the open Reading Defense; true = both picks were real.
    bool jukugoDefend(int leftPick, int rightPick);
    void jukugoAcceptPenalty();
    /// Crack (random part) and Cut (select the radical's STROKES on the
    /// drawn kanji; wrong = crack) — D17: a dead card becomes a playable
    /// part. Both consume the turn.
    Kotoba::Jukugo::Rules::BreakResult jukugoCrack(int index);
    Kotoba::Jukugo::Rules::BreakResult jukugoCut(int index, const std::vector<int> &strokes);

    /* ── The Chain Puzzle (D24) ── */
    bool isChainPuzzleMode() const;
    const Kotoba::ChainPuzzle::Puzzle *getChainPuzzle() const;
    /// Place tray tile @p tile onto the chain's end.
    Kotoba::ChainPuzzle::PlaceResult chainPuzzlePlace(int tile);
    /// Retract the last link; a puzzle must allow retreat.
    bool chainPuzzleUndo();
    /// Every tile back to the tray; the cost record is kept.
    void chainPuzzleReset();
    /// One tile that legally follows the end, or -1.
    int chainPuzzleHint() const;
    /// How forced the remaining path is (1 = only one way home).
    int chainPuzzleSolutions() const;
    /// The next puzzle's length; the ramp lives in the shell's hands.
    void setChainPuzzleShape(int length, int decoys);

    /* ── Kanji Solitaire (D21+D22) ── */
    bool isSolitaireMode() const;
    const Kotoba::Solitaire::Match *getSolitaireMatch() const;
    Kotoba::Jukugo::MoveResult solitairePlay(int tile, int face, bool leftSide);
    Kotoba::Jukugo::MoveResult solitairePlaySolo(int tile, int face);
    bool solitaireDefend(int leftPick, int rightPick);
    void solitaireAcceptPenalty();
    void solitaireExchange(int tile);
    bool solitaireHint();
    bool solitaireHasCompound() const;
    bool solitaireHasAnyPlay() const;
    const Kotoba::Jukugo::KanjiReadings *getSolitaireKanjiInfo(const std::string &kanji) const;
    /// The word a face IS when played alone, or nullptr — the on-ramp.
    const Kotoba::Jukugo::PoolWord *getSolitaireSoloWord(const std::string &kanji) const;
    /// Exchange hand card @p index into the recycling pool, drawing until
    /// playable (one pool cycle max). index < 0 = the least connected.
    void jukugoExchange(int index);
    /// Reveal one legal move at the cost of the next word's reward.
    bool jukugoHint();
    /// False when the position is dead: the shells must SAY so — a game
    /// silently waiting for impossible input reads as broken.
    bool jukugoPlayerHasMove() const;
    /// The possibility tree from the current position, one indented line
    /// per node — the deal's debug view.
    std::vector<std::string> getJukugoDebugTree() const;
    /// A card's own face — readings and meanings for the hover tooltip;
    /// nullptr when the dictionary had nothing.
    const Kotoba::Jukugo::KanjiReadings *getJukugoKanjiInfo(const std::string &literal) const;

    /* ── Sentence Builder (#351) ── */
    bool isSentenceMode() const;
    /// English translation shown as the prompt.
    const std::string &getSentencePrompt() const;
    /// The shuffled tiles the player rearranges.
    std::vector<std::string> getSentenceTiles() const;
    /// Auto-placed trailing punctuation ("" when none).
    std::string getSentenceTrailing() const;
    /// The original sentence, for the result screen.
    const std::string &getSentenceAnswer() const;
    /// Submit the tile order (indices into getSentenceTiles). One shot:
    /// scores and ends the round like the duel/forge submits.
    bool submitSentenceOrder(const std::vector<int> &order);

    /// Curriculum lesson scope for the kanji games (#353). Applies to the
    /// lesson-graded kanji pack the JLPT filter selects; 0 = unbounded end.
    void setLessonRange(int from, int to);

    /* ── Pattern Hunt (#353 phase 2) ── */
    bool isPatternHuntMode() const;
    /// The sentence with the pattern blanked to 〔？〕.
    const std::string &getPatternHuntBlanked() const;
    /// English translation — the context that makes the choice decidable.
    const std::string &getPatternHuntTranslation() const;
    /// Four pattern display strings, as the book prints them.
    std::vector<std::string> getPatternHuntChoices() const;
    int getPatternHuntChosenIndex() const;
    int getPatternHuntCorrectIndex() const;
    /// The original sentence, pattern intact (result screen).
    const std::string &getPatternHuntSentence() const;
    const std::string &getPatternHuntPatternName() const;
    int getPatternHuntLesson() const;
    /// Book page for the cross-reference line; 0 when the pack has none.
    int getPatternHuntPage() const;
    /// Submit a choice; one shot, scores and ends the round.
    bool submitPatternHuntChoice(int index);

    /* ── 外来語 → 和語 (#364) ── */
    bool isGairaigoMode() const;
    /// The katakana loanword being asked about.
    const std::string &getGairaigoPrompt() const;
    /// Four native words, as written; parallel to getGairaigoChoiceReadings().
    std::vector<std::string> getGairaigoChoices() const;
    std::vector<std::string> getGairaigoChoiceReadings() const;
    int getGairaigoChosenIndex() const;
    int getGairaigoCorrectIndex() const;
    /// The meaning both words share — revealed with the answer, not before.
    const std::string &getGairaigoGloss() const;
    /// JMdict's source language ("" when unrecorded) and whether the word is
    /// 和製英語 — both shown on the result card.
    const std::string &getGairaigoSourceLanguage() const;
    bool getGairaigoWasei() const;
    bool submitGairaigoChoice(int index);

    /* ── Sounds the Same: homophones (spec 021, US1) ── */
    bool isHomophoneDuelMode() const;
    /// The shared reading being asked about (kana).
    const std::string &getHomophonePrompt() const;
    /// What the RIGHT word means — the prompt's second half.
    const std::string &getHomophoneGloss() const;
    /// 2–4 written forms sharing the reading, shuffled; parallel to
    /// getHomophoneChoiceGlosses(), which the result screen uses to teach
    /// what each rival actually means.
    std::vector<std::string> getHomophoneChoices() const;
    std::vector<std::string> getHomophoneChoiceGlosses() const;
    int getHomophoneChosenIndex() const;
    int getHomophoneCorrectIndex() const;
    /// Submit a choice; one shot, scores and ends the round.
    bool submitHomophoneChoice(int index);

    /* ── Opposites: antonyms (spec 021, US2) ── */
    bool isAntonymMode() const;
    /// The word whose opposite is asked for, its reading, and the sense
    /// meant (its own gloss) - everything a player may see while playing.
    const std::string &getAntonymPrompt() const;
    const std::string &getAntonymPromptReading() const;
    const std::string &getAntonymPromptGloss() const;
    /// What the RIGHT answer means. Result screen only; never while playing.
    const std::string &getAntonymGloss() const;
    /// 2–4 words, shuffled; parallel to the readings and to the glosses,
    /// which the result screen uses to teach what each rival means.
    std::vector<std::string> getAntonymChoices() const;
    std::vector<std::string> getAntonymChoiceReadings() const;
    std::vector<std::string> getAntonymChoiceGlosses() const;
    int getAntonymChosenIndex() const;
    int getAntonymCorrectIndex() const;
    /// Submit a choice; one shot, scores and ends the round.
    bool submitAntonymChoice(int index);

    /* ── Word relationships shared by every choice mode (spec 021, US3) ── */
    /// Research R7, one function: every JMdict entry that must never be a
    /// wrong answer next to `entryId` - the entries sharing any English
    /// gloss with it, its recorded synonyms (when the corpus carries
    /// WordNet), and every recorded antonym. The entry itself is not in the
    /// set; callers ban it separately.
    /// Identity of the CURRENT round: a counter, bumped every time a round
    /// starts. Shells use it to notice a new deal and reset whatever they
    /// hold locally. It exists so that identity does not have to be taken
    /// from the answer - Sentence Builder used to hash the sentence it was
    /// asking the player to rebuild, which is why the answer was in the
    /// snapshot at all (constitution V).
    uint64_t getRoundId() const;

    std::vector<uint32_t> exclusionSetFor(uint32_t entryId) const;
    /// WordNet's recorded family for an entry: words in the same synset, by
    /// written form or reading, the word itself removed. Empty when the
    /// corpus ships without WORDNET_SYN. Never an answer and never a
    /// distractor (spec 021 US4) - a synset groups meaning families, not
    /// interchangeable words.
    std::vector<std::string> getSynonymsOf(uint32_t entryId) const;
    /// The family of the round's ANSWER, for the result screen. Empty while
    /// the round is being played, because a family names what the answer
    /// means.
    std::vector<std::string> getSameFamily() const;
    /// Where the match log is written ("" before anything was recorded).
    /// The log is what a disputed round is settled from (constitution II);
    /// tests and shells read it from here rather than guessing the path.
    std::string getMatchLogPath() const;

    /* ── Kanji stroke data, for shells that draw it (#370) ── */
    /**
     * @brief One kanji's strokes as polylines, in writing order.
     *
     * The desktop widget reads KanjiVG and flattens the SVG itself; a
     * phone should not have to. Points are already flattened and are in
     * KanjiVG's 109x109 viewBox, so a caller scales by (size / 109).
     * Empty when the kanji has no stroke data.
     */
    struct StrokePolyline
    {
        /// x0,y0,x1,y1,... - flat so it crosses a C ABI as plain numbers.
        std::vector<float> points;
        std::string type; ///< KanjiVG stroke-type annotation, may be empty.
    };
    std::vector<StrokePolyline> getKanjiStrokes(std::uint32_t codepoint) const;

    /* ── Cloze Review (#368) ── */
    bool isClozeMode() const;
    /// The sentence with the target word blanked to 〔？〕.
    const std::string &getClozeBlanked() const;
    /// English translation — the clue that makes the blank decidable.
    const std::string &getClozeTranslation() const;
    /// Four words, as written; parallel to getClozeChoiceReadings().
    std::vector<std::string> getClozeChoices() const;
    std::vector<std::string> getClozeChoiceReadings() const;
    int getClozeChosenIndex() const;
    int getClozeCorrectIndex() const;
    /// The original sentence, word intact (result screen).
    const std::string &getClozeSentence() const;
    /// The answer's gloss (result screen).
    const std::string &getClozeWordMeaning() const;
    /// How many times the player looked the answer up — the round's reason
    /// for existing. 0 when the round fell back to the plain word pool.
    int getClozeLookupCount() const;
    /// The line the answer was last met in ("" when unknown) — the result
    /// screen's "you met this here" moment.
    const std::string &getClozeLookupContext() const;
    /// One token of the round's sentence, for the hoverable sentence view:
    /// the words around the blank can be as unknown as the blanked one.
    /// Dictionary-matched tokens carry a reading (when it differs from the
    /// text) and a short meaning; others have empty strings.
    struct ClozeSentenceToken
    {
        std::string text;
        std::string reading;
        std::string meaning;
    };
    /// The sentence as tokens, in order; texts concatenate to
    /// getClozeSentence(). The blank's info is present — the VIEW masks it
    /// while the round is live, since it would be the answer.
    std::vector<ClozeSentenceToken> getClozeSentenceTokens() const;
    /// Index of the blanked word in getClozeSentenceTokens().
    int getClozeBlankIndex() const;
    bool submitClozeChoice(int index);

    /* ── Configuration ── */
    void setWordSource(WordSource src);
    void setDeckFilter(std::string_view deck);
    void setJlptFilter(std::string_view level);
    void setMinReviewCount(int count);
    void setPosFilter(PartOfSpeech pos);
    void setExcludeLoanWords(bool exclude);
    void setWordLengthRange(int minLen, int maxLen);
    WordSource getWordSource() const;
    PartOfSpeech getPosFilter() const;
    bool getExcludeLoanWords() const;
    int getWordLengthMin() const;
    int getWordLengthMax() const;
    bool reloadWordPool();

    /** True when filters changed but pool hasn't been reloaded yet.
     *  The pool is automatically reloaded on @c startRound(). */
    bool isPoolDirty() const;

    /** True while a background pool reload is in progress. */
    bool isPoolLoading() const;

  private:
    KotobaBattle();
    ~KotobaBattle();
    KotobaBattle(const KotobaBattle &) = delete;
    KotobaBattle &operator=(const KotobaBattle &) = delete;

    struct Impl;
    std::unique_ptr<Impl> pImpl;
};

/* ── Review classification (docs/REPETITION-DESIGN.md §5.3) ── */

/**
 * @brief Which kind of recall a mode actually demands.
 *
 * The judgement the whole tier system rests on, and free rather than buried
 * in the engine for one reason: if a mode is filed under the wrong tier the
 * intervals it earns are wrong forever, and nothing about a running game
 * would look wrong. It is testable here.
 */
KAIWA_API Review::Tier reviewTierOf(GameMode mode);

/**
 * @brief Map a finished round onto SM-2's four answers.
 *
 * The games can observe these four honestly. A six-point self-report they
 * cannot see would be invented precision.
 */
KAIWA_API Review::Grade reviewGradeOf(RoundOutcome outcome, int attemptsUsed, int hintsUsed);

} // namespace Kotoba
