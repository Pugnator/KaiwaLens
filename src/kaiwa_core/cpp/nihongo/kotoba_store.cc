/**
 * @file kotoba_store.cc
 * @brief SQLite persistence layer for ことばバトル game data.
 *
 * Extends ankiconnect.db3 with game_rounds, player_profile,
 * word_performance, review_state, review_log and badges tables.
 * Uses schema_version = 4.
 * (version 1-2 are owned by ac_store).
 */

#include "kotoba_store.hpp"
#include "logger/log.hpp"

#include <algorithm>
#include <stdexcept>

namespace Kotoba
{

/* ── Schema version owned by this module ── */
static constexpr int KOTOBA_SCHEMA_VERSION = 4;

/* ═══════════════════════════ Lifecycle ══════════════════════════════════ */

KotobaStore::KotobaStore(const std::string &dbPath)
{
    try
    {
        db_ = std::make_unique<SQLite::Database>(dbPath, SQLite::OPEN_READWRITE | SQLite::OPEN_CREATE);
        db_->exec("PRAGMA journal_mode = WAL");
        db_->exec("PRAGMA synchronous = NORMAL");
        db_->exec("PRAGMA foreign_keys = ON");
        LOG_INFO("KotobaStore: opened database %s\n", dbPath.c_str());
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore: failed to open database: %s\n", e.what());
    }
}

KotobaStore::~KotobaStore() = default;

/* ════════════════════════════ Schema (T010) ═════════════════════════════ */

static int readSchemaVersion(SQLite::Database &db)
{
    try
    {
        // sync_meta table may not exist yet if KotobaStore opens the DB
        // before AcStore (e.g., in tests).  Guard with IF EXISTS.
        db.exec(R"(
            CREATE TABLE IF NOT EXISTS sync_meta (
                key   TEXT PRIMARY KEY,
                value TEXT
            )
        )");
        SQLite::Statement q(db, "SELECT value FROM sync_meta WHERE key = 'schema_version'");
        if (q.executeStep())
        {
            return std::stoi(q.getColumn(0).getString());
        }
    }
    catch (const std::exception &e) // NOSONAR — mixed SQLite + stoi exceptions
    {
        // sync_meta table may not exist yet; treat as schema version 0
        (void)e;
    }
    return 0;
}

bool KotobaStore::migrate()
{
    if (!db_)
    {
        return false;
    }

    int version = readSchemaVersion(*db_);
    if (version >= KOTOBA_SCHEMA_VERSION)
    {
        LOG_DEBUG("KotobaStore::migrate(): already at version %d\n", version);
        return true;
    }

    LOG_INFO("KotobaStore::migrate(): upgrading from version %d to %d\n", version, KOTOBA_SCHEMA_VERSION);

    try
    {
        SQLite::Transaction tx(*db_);

        // ── game_rounds ──
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS game_rounds (
                id              INTEGER PRIMARY KEY AUTOINCREMENT,
                mode            TEXT    NOT NULL,
                target_reading  TEXT    NOT NULL,
                target_surface  TEXT    NOT NULL,
                target_meaning  TEXT    NOT NULL,
                guesses         TEXT,
                outcome         TEXT    NOT NULL DEFAULT 'in_progress',
                attempts_used   INTEGER DEFAULT 0,
                max_attempts    INTEGER DEFAULT 6,
                hints_used      INTEGER DEFAULT 0,
                time_started    TEXT    NOT NULL DEFAULT CURRENT_TIMESTAMP,
                time_finished   TEXT,
                time_elapsed_ms INTEGER,
                points_earned   INTEGER DEFAULT 0,
                is_boss         INTEGER DEFAULT 0,
                is_daily        INTEGER DEFAULT 0,
                daily_date      TEXT
            )
        )");

        // ── player_profile (singleton) ──
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS player_profile (
                id                INTEGER PRIMARY KEY DEFAULT 1,
                total_games       INTEGER DEFAULT 0,
                total_wins        INTEGER DEFAULT 0,
                total_losses      INTEGER DEFAULT 0,
                current_streak    INTEGER DEFAULT 0,
                best_streak       INTEGER DEFAULT 0,
                total_xp          INTEGER DEFAULT 0,
                level             INTEGER DEFAULT 1,
                daily_streak      INTEGER DEFAULT 0,
                best_daily_streak INTEGER DEFAULT 0,
                last_daily_date   TEXT,
                created_at        TEXT    DEFAULT CURRENT_TIMESTAMP,
                updated_at        TEXT    DEFAULT CURRENT_TIMESTAMP
            )
        )");

        // ── word_performance ──
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS word_performance (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                reading       TEXT    NOT NULL UNIQUE,
                surface       TEXT    NOT NULL,
                times_shown   INTEGER DEFAULT 0,
                times_correct INTEGER DEFAULT 0,
                times_failed  INTEGER DEFAULT 0,
                avg_attempts  REAL    DEFAULT 0.0,
                last_shown    TEXT,
                weight_boost  REAL    DEFAULT 1.0
            )
        )");

        // ── badges ──
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS badges (
                id          TEXT PRIMARY KEY,
                name        TEXT NOT NULL,
                description TEXT NOT NULL,
                unlocked    INTEGER DEFAULT 0,
                unlocked_at TEXT
            )
        )");

        // ── review_state (schema 4) ──
        //
        // Keyed on the JMdict entry id, deliberately, because word_performance
        // above is keyed on the READING and that conflates words which are not
        // the same word. きゅう alone covers 急, 球, 給, 旧 and 九; answering
        // one of them currently marks the whole family as practised, and
        // `surface` is overwritten by whichever was seen last. The project
        // already knows better - Homophone Duel is an entire mode built on
        // those being distinct - and a scheduler inheriting that error would
        // do worse than mis-count: it would stop showing words the learner has
        // never actually seen.
        //
        // This table does not migrate word_performance; it supersedes it for
        // scheduling. word_performance keeps driving the old weighted draw
        // until selection moves over, and can be retired then.
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS review_state (
                entry_id      INTEGER PRIMARY KEY,
                surface       TEXT    NOT NULL,
                reading       TEXT    NOT NULL,
                reps          INTEGER DEFAULT 0,
                lapses        INTEGER DEFAULT 0,
                ease          REAL    DEFAULT 2.5,
                interval_days REAL    DEFAULT 0,
                tier          INTEGER DEFAULT 0,
                last_reviewed INTEGER,
                due           INTEGER,
                graduated     INTEGER DEFAULT 0
            )
        )");

        // ── review_log (schema 4) ──
        //
        // Written before anything reads it, on purpose (docs/REPETITION-DESIGN
        // §7). A scheduler is the easiest thing in software to believe in
        // without evidence: it emits plausible numbers whatever it does, and
        // the loop that would contradict it is months long. Recording every
        // review from the day the games start reporting means there is a
        // retention baseline to judge the scheduler against when it ships,
        // rather than an opinion formed after the fact.
        //
        // `passive` is reserved for §5.1 - a word met while reading and not
        // looked up. Nothing writes 1 yet; the column exists so the baseline
        // and the later data share one shape.
        db_->exec(R"(
            CREATE TABLE IF NOT EXISTS review_log (
                id            INTEGER PRIMARY KEY AUTOINCREMENT,
                entry_id      INTEGER NOT NULL,
                reviewed_at   INTEGER NOT NULL,
                mode          TEXT    NOT NULL,
                tier          INTEGER NOT NULL,
                grade         INTEGER NOT NULL,
                interval_days REAL    DEFAULT 0,
                ease_before   REAL    DEFAULT 0,
                passive       INTEGER DEFAULT 0
            )
        )");

        // ── Indexes ──
        db_->exec("CREATE INDEX IF NOT EXISTS idx_review_due ON review_state(due)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_review_graduated ON review_state(graduated)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_review_log_entry ON review_log(entry_id)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_review_log_at ON review_log(reviewed_at)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_game_round_mode ON game_rounds(mode)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_game_round_daily ON game_rounds(daily_date)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_game_round_outcome ON game_rounds(outcome)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_word_perf_weight ON word_performance(weight_boost DESC)");
        db_->exec("CREATE INDEX IF NOT EXISTS idx_word_perf_last_shown ON word_performance(last_shown)");

        // ── Default data ──
        db_->exec("INSERT OR IGNORE INTO player_profile (id) VALUES (1)");

        db_->exec(R"(
            INSERT OR IGNORE INTO badges (id, name, description) VALUES
                ('first_win',   'First Victory',  'Win your first round'),
                ('streak_5',    'On Fire',        'Reach a 5-win streak'),
                ('streak_10',   'Unstoppable',    'Reach a 10-win streak'),
                ('pure_recall', 'Pure Recall',    'Win a round without using any hints'),
                ('speed_demon', 'Speed Demon',    'Win a round in under 30 seconds'),
                ('boss_slayer', 'Boss Slayer',    'Defeat a boss word'),
                ('daily_7',     'Weekly Warrior', 'Complete 7 daily challenges in a row'),
                ('vocab_100',   'Century Club',   'Encounter 100 unique words in games')
        )");

        // ── Bump schema version ──
        db_->exec("INSERT OR REPLACE INTO sync_meta(key, value) VALUES('schema_version', '4')");

        tx.commit();
        LOG_INFO("KotobaStore::migrate(): success\n");
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::migrate(): failed: %s\n", e.what());
        return false;
    }
}

/* ═══════════════════════ Player Profile (T011) ═════════════════════════ */

PlayerProfile KotobaStore::loadProfile() const
{
    PlayerProfile p;
    if (!db_)
    {
        return p;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT total_games, total_wins, total_losses,
                   current_streak, best_streak,
                   total_xp, level,
                   daily_streak, best_daily_streak, last_daily_date
            FROM player_profile WHERE id = 1
        )");

        if (q.executeStep())
        {
            p.totalGames = q.getColumn(0).getInt();
            p.totalWins = q.getColumn(1).getInt();
            p.totalLosses = q.getColumn(2).getInt();
            p.currentStreak = q.getColumn(3).getInt();
            p.bestStreak = q.getColumn(4).getInt();
            p.totalXp = q.getColumn(5).getInt();
            p.level = q.getColumn(6).getInt();
            p.dailyStreak = q.getColumn(7).getInt();
            p.bestDailyStreak = q.getColumn(8).getInt();
            p.lastDailyDate = q.getColumn(9).getString();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::loadProfile(): %s\n", e.what());
    }
    return p;
}

bool KotobaStore::saveProfile(const PlayerProfile &profile) const
{
    if (!db_)
    {
        return false;
    }

    try
    {
        SQLite::Statement stmt(*db_, R"(
            UPDATE player_profile SET
                total_games       = ?,
                total_wins        = ?,
                total_losses      = ?,
                current_streak    = ?,
                best_streak       = ?,
                total_xp          = ?,
                level             = ?,
                daily_streak      = ?,
                best_daily_streak = ?,
                last_daily_date   = ?,
                updated_at        = CURRENT_TIMESTAMP
            WHERE id = 1
        )");

        stmt.bind(1, profile.totalGames);
        stmt.bind(2, profile.totalWins);
        stmt.bind(3, profile.totalLosses);
        stmt.bind(4, profile.currentStreak);
        stmt.bind(5, profile.bestStreak);
        stmt.bind(6, profile.totalXp);
        stmt.bind(7, profile.level);
        stmt.bind(8, profile.dailyStreak);
        stmt.bind(9, profile.bestDailyStreak);
        stmt.bind(10, profile.lastDailyDate);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::saveProfile(): %s\n", e.what());
        return false;
    }
}

/* ═══════════════════════ Game Rounds (T012) ═════════════════════════════ */

bool KotobaStore::insertRound(const GameRound &r) const
{
    if (!db_)
    {
        return false;
    }

    try
    {
        SQLite::Statement stmt(*db_, R"(
            INSERT INTO game_rounds
                (mode, target_reading, target_surface, target_meaning,
                 guesses, outcome, attempts_used, max_attempts, hints_used,
                 time_started, time_finished, time_elapsed_ms,
                 points_earned, is_boss, is_daily, daily_date)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
        )");

        stmt.bind(1, r.mode);
        stmt.bind(2, r.targetReading);
        stmt.bind(3, r.targetSurface);
        stmt.bind(4, r.targetMeaning);
        stmt.bind(5, r.guessesJson);
        stmt.bind(6, r.outcome);
        stmt.bind(7, r.attemptsUsed);
        stmt.bind(8, r.maxAttempts);
        stmt.bind(9, r.hintsUsed);
        stmt.bind(10, r.timeStarted);
        stmt.bind(11, r.timeFinished);
        stmt.bind(12, r.timeElapsedMs);
        stmt.bind(13, r.pointsEarned);
        stmt.bind(14, r.isBoss ? 1 : 0);
        stmt.bind(15, r.isDaily ? 1 : 0);
        stmt.bind(16, r.dailyDate);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::insertRound(): %s\n", e.what());
        return false;
    }
}

bool KotobaStore::checkDailyCompleted(const std::string &date) const
{
    if (!db_)
    {
        return false;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT COUNT(*) FROM game_rounds
            WHERE is_daily = 1 AND daily_date = ? AND outcome IN ('win', 'loss')
        )");
        q.bind(1, date);
        if (q.executeStep())
        {
            return q.getColumn(0).getInt() > 0;
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::checkDailyCompleted(): %s\n", e.what());
    }
    return false;
}
/* T039: Return previous daily challenge points, or -1 if not played today. */
int KotobaStore::getDailyResult(const std::string &date) const
{
    if (!db_)
    {
        return -1;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT points_earned FROM game_rounds
            WHERE is_daily = 1 AND daily_date = ?
              AND outcome IN ('win', 'loss')
            ORDER BY id DESC LIMIT 1
        )");
        q.bind(1, date);
        if (q.executeStep())
        {
            return q.getColumn(0).getInt();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::getDailyResult(): %s\n", e.what());
    }
    return -1;
}
std::vector<std::string> KotobaStore::getDailyCompletedDates() const
{
    std::vector<std::string> dates;
    if (!db_)
    {
        return dates;
    }
    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT DISTINCT daily_date FROM game_rounds
            WHERE is_daily = 1 AND outcome IN ('win', 'loss')
            ORDER BY daily_date
        )");
        while (q.executeStep())
        {
            dates.push_back(q.getColumn(0).getString());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::getDailyCompletedDates(): %s\n", e.what());
    }
    return dates;
}

/* ═══════════════════ Word Performance (T013) ═══════════════════════════ */

bool KotobaStore::upsertWordPerformance(const std::string &reading, const std::string &surface, int correct, int failed,
                                        float attempts, float weightBoost) const
{
    if (!db_)
    {
        return false;
    }

    try
    {
        SQLite::Statement stmt(*db_, R"(
            INSERT INTO word_performance
                (reading, surface, times_shown, times_correct, times_failed,
                 avg_attempts, last_shown, weight_boost)
            VALUES (?, ?, 1, ?, ?, ?, CURRENT_TIMESTAMP, ?)
            ON CONFLICT(reading) DO UPDATE SET
                times_shown   = times_shown + 1,
                times_correct = times_correct + excluded.times_correct,
                times_failed  = times_failed + excluded.times_failed,
                avg_attempts  = (avg_attempts * (times_shown - 1) + excluded.avg_attempts) / times_shown,
                last_shown    = CURRENT_TIMESTAMP,
                weight_boost  = excluded.weight_boost
        )");

        stmt.bind(1, reading);
        stmt.bind(2, surface);
        stmt.bind(3, correct);
        stmt.bind(4, failed);
        stmt.bind(5, static_cast<double>(attempts));
        // Clamp weight_boost to [0.1, 10.0] per data-model.md validation rules
        float clampedWeight = std::clamp(weightBoost, 0.1f, 10.0f);
        stmt.bind(6, static_cast<double>(clampedWeight));
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::upsertWordPerformance(): %s\n", e.what());
        return false;
    }
}

std::vector<WordPerformance> KotobaStore::getWeightedWords(int limit) const
{
    std::vector<WordPerformance> result;
    if (!db_)
    {
        return result;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT reading, surface, times_shown, times_correct, times_failed,
                   avg_attempts, last_shown, weight_boost
            FROM word_performance
            ORDER BY weight_boost DESC, last_shown ASC
            LIMIT ?
        )");
        q.bind(1, limit);

        while (q.executeStep())
        {
            WordPerformance wp;
            wp.reading = q.getColumn(0).getString();
            wp.surface = q.getColumn(1).getString();
            wp.timesShown = q.getColumn(2).getInt();
            wp.timesCorrect = q.getColumn(3).getInt();
            wp.timesFailed = q.getColumn(4).getInt();
            wp.avgAttempts = static_cast<float>(q.getColumn(5).getDouble());
            wp.lastShown = q.getColumn(6).getString();
            wp.weightBoost = static_cast<float>(q.getColumn(7).getDouble());
            result.push_back(std::move(wp));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::getWeightedWords(): %s\n", e.what());
    }
    return result;
}

WordPerformance KotobaStore::getWordPerformance(const std::string &reading) const
{
    WordPerformance wp{};
    if (!db_)
    {
        return wp;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT reading, surface, times_shown, times_correct, times_failed,
                   avg_attempts, last_shown, weight_boost
            FROM word_performance
            WHERE reading = ?
            LIMIT 1
        )");
        q.bind(1, reading);

        if (q.executeStep())
        {
            wp.reading = q.getColumn(0).getString();
            wp.surface = q.getColumn(1).getString();
            wp.timesShown = q.getColumn(2).getInt();
            wp.timesCorrect = q.getColumn(3).getInt();
            wp.timesFailed = q.getColumn(4).getInt();
            wp.avgAttempts = static_cast<float>(q.getColumn(5).getDouble());
            wp.lastShown = q.getColumn(6).getString();
            wp.weightBoost = static_cast<float>(q.getColumn(7).getDouble());
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::getWordPerformance(): %s\n", e.what());
    }
    return wp;
}

/* ═════════════════ Spaced repetition (REPETITION-DESIGN) ════════════════ */

std::optional<KotobaStore::ReviewRow> KotobaStore::loadReviewState(std::uint32_t entryId) const
{
    if (!db_)
    {
        return std::nullopt;
    }
    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT entry_id, surface, reading, reps, lapses, ease, interval_days,
                   tier, last_reviewed, due, graduated
            FROM review_state WHERE entry_id = ?
        )");
        q.bind(1, static_cast<int64_t>(entryId));
        if (!q.executeStep())
        {
            return std::nullopt;
        }
        ReviewRow row;
        row.entryId = static_cast<std::uint32_t>(q.getColumn(0).getInt64());
        row.surface = q.getColumn(1).getString();
        row.reading = q.getColumn(2).getString();
        row.state.reps = q.getColumn(3).getInt();
        row.state.lapses = q.getColumn(4).getInt();
        row.state.ease = q.getColumn(5).getDouble();
        row.state.intervalDays = q.getColumn(6).getDouble();
        row.state.tier = static_cast<Review::Tier>(q.getColumn(7).getInt());
        row.lastReviewedUnix = q.getColumn(8).getInt64();
        row.dueUnix = q.getColumn(9).getInt64();
        row.graduated = q.getColumn(10).getInt() != 0;
        return row;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::loadReviewState(): %s\n", e.what());
        return std::nullopt;
    }
}

bool KotobaStore::saveReviewState(const ReviewRow &row) const
{
    if (!db_ || row.entryId == 0)
    {
        return false;
    }
    try
    {
        SQLite::Statement stmt(*db_, R"(
            INSERT INTO review_state
                (entry_id, surface, reading, reps, lapses, ease, interval_days,
                 tier, last_reviewed, due, graduated)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
            ON CONFLICT(entry_id) DO UPDATE SET
                surface       = excluded.surface,
                reading       = excluded.reading,
                reps          = excluded.reps,
                lapses        = excluded.lapses,
                ease          = excluded.ease,
                interval_days = excluded.interval_days,
                tier          = excluded.tier,
                last_reviewed = excluded.last_reviewed,
                due           = excluded.due,
                graduated     = excluded.graduated
        )");
        stmt.bind(1, static_cast<int64_t>(row.entryId));
        stmt.bind(2, row.surface);
        stmt.bind(3, row.reading);
        stmt.bind(4, row.state.reps);
        stmt.bind(5, row.state.lapses);
        stmt.bind(6, row.state.ease);
        stmt.bind(7, row.state.intervalDays);
        stmt.bind(8, static_cast<int>(row.state.tier));
        stmt.bind(9, static_cast<int64_t>(row.lastReviewedUnix));
        stmt.bind(10, static_cast<int64_t>(row.dueUnix));
        stmt.bind(11, row.graduated ? 1 : 0);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::saveReviewState(): %s\n", e.what());
        return false;
    }
}

bool KotobaStore::logReview(const ReviewEvent &event) const
{
    if (!db_ || event.entryId == 0)
    {
        return false;
    }
    try
    {
        SQLite::Statement stmt(*db_, R"(
            INSERT INTO review_log
                (entry_id, reviewed_at, mode, tier, grade, interval_days, ease_before, passive)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?)
        )");
        stmt.bind(1, static_cast<int64_t>(event.entryId));
        stmt.bind(2, static_cast<int64_t>(event.reviewedAtUnix));
        stmt.bind(3, event.mode);
        stmt.bind(4, static_cast<int>(event.tier));
        stmt.bind(5, static_cast<int>(event.grade));
        stmt.bind(6, event.intervalDaysTested);
        stmt.bind(7, event.easeBefore);
        stmt.bind(8, event.passive ? 1 : 0);
        stmt.exec();
        return true;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::logReview(): %s\n", e.what());
        return false;
    }
}

std::vector<KotobaStore::ReviewRow> KotobaStore::dueForReview(std::int64_t nowUnix, int limit) const
{
    std::vector<ReviewRow> out;
    if (!db_)
    {
        return out;
    }
    try
    {
        // Most overdue first, and graduates left out entirely. That ordering
        // is the whole difference from word_performance's
        //   ORDER BY weight_boost DESC, last_shown ASC
        // which is a fixed priority: it cannot say "not yet" about anything.
        SQLite::Statement q(*db_, R"(
            SELECT entry_id, surface, reading, reps, lapses, ease, interval_days,
                   tier, last_reviewed, due, graduated
            FROM review_state
            WHERE graduated = 0 AND due <= ?
            ORDER BY due ASC
            LIMIT ?
        )");
        q.bind(1, static_cast<int64_t>(nowUnix));
        q.bind(2, limit);
        while (q.executeStep())
        {
            ReviewRow row;
            row.entryId = static_cast<std::uint32_t>(q.getColumn(0).getInt64());
            row.surface = q.getColumn(1).getString();
            row.reading = q.getColumn(2).getString();
            row.state.reps = q.getColumn(3).getInt();
            row.state.lapses = q.getColumn(4).getInt();
            row.state.ease = q.getColumn(5).getDouble();
            row.state.intervalDays = q.getColumn(6).getDouble();
            row.state.tier = static_cast<Review::Tier>(q.getColumn(7).getInt());
            row.lastReviewedUnix = q.getColumn(8).getInt64();
            row.dueUnix = q.getColumn(9).getInt64();
            row.graduated = q.getColumn(10).getInt() != 0;
            out.push_back(std::move(row));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::dueForReview(): %s\n", e.what());
    }
    return out;
}

int KotobaStore::reviewLogSize() const
{
    if (!db_)
    {
        return 0;
    }
    try
    {
        SQLite::Statement q(*db_, "SELECT COUNT(*) FROM review_log");
        if (q.executeStep())
        {
            return q.getColumn(0).getInt();
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::reviewLogSize(): %s\n", e.what());
    }
    return 0;
}

/* ══════════════════════════ Badges (T014) ═══════════════════════════════ */

std::vector<Badge> KotobaStore::loadBadges() const
{
    std::vector<Badge> result;
    if (!db_)
    {
        return result;
    }

    try
    {
        SQLite::Statement q(*db_, R"(
            SELECT id, name, description, unlocked, unlocked_at
            FROM badges
        )");

        while (q.executeStep())
        {
            Badge b;
            b.id = q.getColumn(0).getString();
            b.name = q.getColumn(1).getString();
            b.description = q.getColumn(2).getString();
            b.unlocked = q.getColumn(3).getInt() != 0;
            b.unlockedAt = q.getColumn(4).getString();
            result.push_back(std::move(b));
        }
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::loadBadges(): %s\n", e.what());
    }
    return result;
}

bool KotobaStore::unlockBadge(const std::string &id) const
{
    if (!db_)
    {
        return false;
    }

    try
    {
        SQLite::Statement stmt(*db_, R"(
            UPDATE badges SET unlocked = 1, unlocked_at = CURRENT_TIMESTAMP
            WHERE id = ? AND unlocked = 0
        )");
        stmt.bind(1, id);
        stmt.exec();
        return db_->getChanges() > 0;
    }
    catch (const SQLite::Exception &e)
    {
        LOG_INFO("KotobaStore::unlockBadge(): %s\n", e.what());
        return false;
    }
}

} // namespace Kotoba
