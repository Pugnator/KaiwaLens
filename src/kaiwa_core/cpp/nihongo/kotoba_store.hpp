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
#include <SQLiteCpp/SQLiteCpp.h>
#include <memory>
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

        bool upsertWordPerformance(const std::string &reading,
                                   const std::string &surface,
                                   int correct, int failed,
                                   float attempts, float weightBoost) const;
        std::vector<WordPerformance> getWeightedWords(int limit) const;
        WordPerformance getWordPerformance(const std::string &reading) const;

        /* ── Badges ── */

        std::vector<Badge> loadBadges() const;
        bool unlockBadge(const std::string &id) const;

    private:
        std::unique_ptr<SQLite::Database> db_;
    };

} // namespace Kotoba
