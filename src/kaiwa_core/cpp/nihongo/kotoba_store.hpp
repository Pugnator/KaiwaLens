/**
 * @file kotoba_store.hpp
 * @brief SQLite persistence layer for ことばバトル game data.
 *
 * Internal header — not part of the public API. Handles schema migration,
 * player profile CRUD, game round persistence, word performance tracking,
 * and badge operations. Extends the existing ankiconnect.db3 database.
 */

#pragma once

#include <nihongo/kotoba_battle.hpp>
#include <nihongo/review_scheduler.hpp>
#include <SQLiteCpp/SQLiteCpp.h>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace Kotoba
{

/**
 * @brief Internal representation of a completed game round for persistence.
 */
struct GameRound
{
    std::string mode;
    std::string targetReading;
    std::string targetSurface;
    std::string targetMeaning;
    std::string guessesJson; // JSON array of guess strings
    std::string outcome;     // "win", "loss", "abandoned"
    int attemptsUsed = 0;
    int maxAttempts = 6;
    int hintsUsed = 0;
    std::string timeStarted;
    std::string timeFinished;
    int timeElapsedMs = 0;
    int pointsEarned = 0;
    bool isBoss = false;
    bool isDaily = false;
    std::string dailyDate;
};

/**
 * @brief SQLite repository for ことばバトル game data.
 *
 * All methods are intended to be called from the game engine thread.
 * The database handle is shared with the AnkiConnect store (same .db3 file).
 */
class KotobaStore
{
  public:
    /**
     * @brief Construct a KotobaStore with its own database connection.
     * @param dbPath Path to the ankiconnect.db3 file.
     */
    explicit KotobaStore(const std::string &dbPath);
    ~KotobaStore();

    /* ── Schema ── */

    /** Run schema migration if schema_version < 3 (kotoba tables). */
    bool migrate();

    /* ── Player Profile ── */

    PlayerProfile loadProfile() const;
    bool saveProfile(const PlayerProfile &profile) const;

    /* ── Game Rounds ── */

    bool insertRound(const GameRound &round) const;
    bool checkDailyCompleted(const std::string &date) const;

    /** T039: Return the points earned for today's daily challenge, or -1 if not played. */
    int getDailyResult(const std::string &date) const;

    /** Return all dates (YYYY-MM-DD) where the user completed a daily challenge. */
    std::vector<std::string> getDailyCompletedDates() const;

    /* ── Word Performance ── */

    /// `entryId` 0 means the word has no dictionary identity (Anki-sourced),
    /// and those are still told apart by their reading alone - see §3.1.
    bool upsertWordPerformance(std::uint32_t entryId, const std::string &reading, const std::string &surface,
                               int correct, int failed, float attempts, float weightBoost) const;

    /// `limit` <= 0 means every row. Passing 0 once meant "return nothing",
    /// which is the bug the whole adaptive draw was silently sitting on.
    std::vector<WordPerformance> getWeightedWords(int limit) const;

    /// The one row for this word, or a default-constructed value when it has
    /// never been seen. Used instead of scanning the table for a single word.
    WordPerformance getWordPerformance(std::uint32_t entryId, const std::string &reading) const;

    /// Any row carrying this reading, preferring one that has a dictionary
    /// identity. Inherently ambiguous - きゅう may have five rows now - and
    /// kept only for the reading-keyed public accessor. Prefer the overload
    /// above wherever an entry id is in hand.
    WordPerformance getWordPerformanceByReading(const std::string &reading) const;

    /// How many distinct words have ever been played. Answers the two
    /// questions - vocabulary coverage and the Century Club badge - that
    /// used to load the entire table to call size() on it.
    int wordPerformanceCount() const;

    /* ── Spaced repetition (docs/REPETITION-DESIGN.md) ── */

    /// One word's place in the schedule. Keyed on the JMdict entry id rather
    /// than the reading, because きゅう is five different words and
    /// word_performance above cannot tell them apart.
    struct ReviewRow
    {
        std::uint32_t entryId = 0;
        std::string surface;
        std::string reading;
        Review::State state;
        std::int64_t lastReviewedUnix = 0;
        std::int64_t dueUnix = 0;
        bool graduated = false;
    };

    /// One review as it happened. Recorded whether or not anything schedules
    /// from it yet: §7 wants a retention baseline accumulating BEFORE the
    /// scheduler is believed, not opinions formed afterwards.
    struct ReviewEvent
    {
        std::uint32_t entryId = 0;
        std::int64_t reviewedAtUnix = 0;
        std::string mode; ///< the game mode that asked
        Review::Tier tier = Review::Tier::Recognition;
        Review::Grade grade = Review::Grade::Good;
        double intervalDaysTested = 0.0; ///< the gap this review was testing
        double easeBefore = 0.0;
        bool passive = false; ///< reserved for §5.1; nothing sets it yet
    };

    /// Nullopt when the word has never been scheduled.
    std::optional<ReviewRow> loadReviewState(std::uint32_t entryId) const;
    bool saveReviewState(const ReviewRow &row) const;

    /// Append-only. Never read by the scheduler - only by whoever asks the
    /// retention question later.
    bool logReview(const ReviewEvent &event) const;

    /// Words due at or before `nowUnix`, most overdue first, graduates
    /// excluded. Ordering by due date is what makes this a schedule rather
    /// than the static priority queue word_performance offers.
    /// `limit` <= 0 means every due word.
    std::vector<ReviewRow> dueForReview(std::int64_t nowUnix, int limit) const;

    /// How many reviews have been recorded. The honest answer to "is there
    /// enough data yet to judge the scheduler?".
    int reviewLogSize() const;

    /// The due date of one scheduled word. Deliberately without the strings:
    /// selection reads this for every scheduled word on every round and needs
    /// the dates, not the surfaces.
    struct ScheduleEntry
    {
        std::uint32_t entryId = 0;
        std::int64_t dueUnix = 0;
        bool graduated = false;
    };

    /// Every word the scheduler knows about, due or not. dueForReview() alone
    /// can only ever ADD urgency; holding a word back until its interval has
    /// elapsed - the half that makes this a schedule - needs the words that
    /// are NOT due as well.
    std::vector<ScheduleEntry> reviewSchedule() const;

    /* ── Badges ── */

    std::vector<Badge> loadBadges() const;
    bool unlockBadge(const std::string &id) const;

  private:
    std::unique_ptr<SQLite::Database> db_;
};

} // namespace Kotoba
