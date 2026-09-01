/**
 * @file kotoba_match_log.hpp
 * @brief The match record — a chess score sheet for Jukugo Dominoes.
 *
 * Playtesting produces impressions ("felt off"); this produces evidence.
 * Every match writes one line per ply in a notation dense enough to read
 * at a glance and regular enough to parse, so a session can be replayed,
 * diffed, and counted: how often was the position dead, how often did the
 * player defend rather than fold, which words came back, where matches
 * are actually lost.
 *
 * One folder, one file per session (an app run), appended match by match
 * — the same shape a chess engine's game log has, for the same reason:
 * the record outlives the session that made it.
 *
 * Notation, one ply per line:
 *
 *     12. P 学+生=学生 (がくせい) +18* c1.25 h4 y11
 *         |  |             |        |     |   |  the yama (pool) size
 *         |  |             |        |     |   the hand size after the ply
 *         |  |             |        |     confidence after the ply
 *         |  |             |        points; * = NEW discovery
 *         |  |             the word formed, with its reading
 *         |  the ply: P play, X exchange, D defend, F fold, ! invalid,
 *         |            H hint, C cpu play, E cpu exchange,
 *         |            K crack, T cut (D17: card broken into a part)
 *         the ply number (both sides share the count, as in chess)
 *
 * Headers open a match ([Oya "学"], [Hand "生校車人"], …) and a result
 * line closes it, so a file is a sequence of complete, self-describing
 * games.
 */
#pragma once

#include <mutex>
#include <string>
#include <utility>
#include <vector>

namespace Kotoba::Jukugo
{

struct Match;
struct PlayedWord;

/**
 * @brief Appends one session's matches to one file.
 *
 * Failure is always silent: a log that cannot be written must never
 * interrupt a game. Construction picks the file name; nothing is created
 * until the first match starts, so a session that plays nothing leaves
 * no litter.
 */
class MatchLog
{
  public:
    /// @param dir  Folder for session files; created on demand.
    explicit MatchLog(std::string dir);

    /// True once a file exists on disk (i.e. a match was recorded).
    bool active() const
    {
        return started_;
    }
    const std::string &path() const
    {
        return path_;
    }

    /// Open a new match: headers describing the deal.
    void beginMatch(const Match &m, const std::string &mode, const std::string &opponent);
    /// A word was played (by either side).
    void word(const Match &m, const PlayedWord &played);
    /// An invalid pair was attempted; @p defenseOpened tells which follows.
    void invalid(const Match &m, const std::string &left, const std::string &right, bool defenseOpened);
    /// A defense resolved: defended / failed / folded.
    void defense(const Match &m, const std::string &verdict, const std::string &truth);
    /// A hand card went back to the yama (player or CPU).
    void exchanged(const Match &m, const std::string &card, bool byPlayer);
    /// A card was cracked or cut into a part (D17). @p wasCut and
    /// @p correct distinguish a named radical from a lucky shatter;
    /// @p detail carries the cut's audit trail (picked strokes + the
    /// accepted keys), because "I picked exactly 土" must be checkable
    /// from the log alone (field request).
    void broke(const Match &m, bool wasCut, bool correct, const std::string &from, const std::string &to,
               const std::string &detail);
    /// A hint was bought.
    void hint(const Match &m, const std::string &card);
    /// Close the match with its outcome and final scores.
    void endMatch(const Match &m);

    /* ── Generic entries (D23): the solitaire's state is not a
     *    Jukugo::Match, and the log must not care. The battle engine
     *    composes the lines; the log owns numbering, locking and the
     *    file. ── */

    /// Open a match with free-form headers; [Match] and [Date] are
    /// added here so numbering stays the log's job.
    void beginMatch(const std::string &mode, const std::string &opponent,
                    const std::vector<std::pair<std::string, std::string>> &headers);
    /// One already-formatted ply; the "  12. " prefix is added.
    void ply(const std::string &line);
    /// Close with free-form result headers.
    void closeMatch(const std::vector<std::pair<std::string, std::string>> &headers);

  private:
    void write(const std::string &line);
    /// "  12. " — the ply number, incremented per recorded ply.
    std::string plyPrefix();
    /// " c1.25 h4 y11" — the state trailer every ply line carries.
    static std::string trailer(const Match &m);

    /// Rounds start on a worker thread while the UI thread logs hints and
    /// clicks: without this the two interleaved mid-line, splicing a hint
    /// into the middle of the match headers (caught by the log itself).
    std::mutex mutex_;
    std::string dir_;
    std::string path_;
    bool started_ = false;
    bool broken_ = false; ///< a failed write disables the log for good
    int ply_ = 0;
    int matchNumber_ = 0;
};

} // namespace Kotoba::Jukugo
