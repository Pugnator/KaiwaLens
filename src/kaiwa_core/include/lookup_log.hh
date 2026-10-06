/**
 * @file lookup_log.hh
 * @brief The user's own record of every word they had to look up (#368).
 *
 * An OCR reading companion knows something no flashcard app can: exactly
 * which words the user met in the wild and needed help with, how often, and
 * in which sentence. The count of repeat lookups IS the forget counter —
 * every lookup after the first is a moment the word was met and not
 * remembered, with no grading step asked of anyone.
 *
 * Lives in the user database (Settings::getUserDatabasePath(), beside
 * UserNotes) — this is the learner's history, not corpus data, and it
 * survives corpus rebuilds.
 *
 * Honesty of the numbers: callers must record only DELIBERATE lookups the
 * user actually read — the hover pipeline records after a lookup completes
 * un-abandoned, so drive-by words the cursor crossed never count — and
 * record() itself debounces repeats of the same word within a short window,
 * so re-hovering the same card is one meeting, not five.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstdint>
#include <ctime>
#include <memory>
#include <string>
#include <vector>

namespace Notes
{

/// What the card and the review queue want to know about one word.
struct LookupStats
{
    int32_t count = 0;        ///< Deliberate lookups, debounced.
    int32_t distinctDays = 0; ///< Days on which it was looked up.
    std::time_t firstSeen = 0;
    std::time_t lastSeen = 0;
    std::string lastContext; ///< The OCR line of the most recent meeting.
};

/// One row of the "you keep forgetting these" queue.
struct FrequentLookup
{
    std::string word;
    int32_t count = 0;
    std::time_t lastSeen = 0;
};

class KAIWA_API LookupLog
{
  public:
    LookupLog();
    ~LookupLog();
    LookupLog(const LookupLog &) = delete;
    LookupLog &operator=(const LookupLog &) = delete;

    /**
     * @brief Record one deliberate lookup of @p word.
     *
     * @param context The line the word was met in (the OCR'd text), "" when
     *        the source has none (clipboard lookups).
     * @return true when an event was written; false when debounced (same
     *         word within the last 10 minutes) or on storage failure.
     */
    bool record(const std::string &word, const std::string &context);

    /// Everything known about @p word's history. Zeroed stats when never
    /// looked up.
    LookupStats stats(const std::string &word) const;

    /// Words by lookup count, descending — the natural review queue.
    std::vector<FrequentLookup> mostLookedUp(int32_t limit) const;

    /// Latest lookups, newest first, one row per event.
    std::vector<FrequentLookup> recent(int32_t limit) const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace Notes
