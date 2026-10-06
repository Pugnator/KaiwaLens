/**
 * @file release_notes.hh
 * @brief What to greet the user with, and what to tell them changed.
 *
 * Two questions, both answerable without a window, so both are answered here:
 *
 *   1. Is this a first run, an update, or an ordinary launch?
 *   2. Which release notes are new to this person?
 *
 * The notes themselves are `RELEASE-NOTES.md` at the repository root,
 * embedded in the binary at build time. One file is both the changelog a
 * reader browses on the repository and the text the application shows, so
 * the two cannot drift — a changelog that disagrees with the product is
 * worse than no changelog.
 *
 * Renderer-free on purpose, like popup_text, familiarity and reading_strip:
 * kaiwa_app has no GUI test harness, so every decision this feature makes is
 * a function in this file and the window only draws the answer.
 */
#pragma once

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

namespace KaiwaUI::Release
{

/// One released version and what changed in it.
struct Entry
{
    std::string version;            ///< "0.40.28", exactly as written.
    std::string headline;           ///< Optional text after the version on the same line.
    std::vector<std::string> items; ///< The bullet points, in file order.
};

/**
 * @brief Parse the notes file.
 *
 * The format is the smallest thing that is also readable as Markdown:
 *
 *     ## 0.40.28 — The reading strip
 *     - Watch mode can show one line under the video.
 *     - Words are coloured by how often you have looked them up.
 *
 * `## ` starts a version; the first word after it is the version and the
 * rest, minus a leading dash, is the headline. `- ` adds an item to the
 * version currently open. Everything else is ignored, so prose between
 * sections costs nothing and a heading level that is not `##` cannot
 * accidentally become a release.
 *
 * Total: malformed input yields fewer entries, never an exception. A broken
 * changelog must not stop the application starting.
 */
std::vector<Entry> parseNotes(const std::string &markdown);

/**
 * @brief Order two dotted versions: -1, 0 or +1.
 *
 * Compares numerically component by component, so 0.40.9 is older than
 * 0.40.28 — which string comparison gets backwards, and which is the whole
 * reason this exists. A missing component counts as 0, so "1.2" equals
 * "1.2.0". A component that is not a number counts as 0 rather than
 * throwing: a version somebody hand-edited should not crash the greeting.
 */
int32_t compareVersions(const std::string &a, const std::string &b);

/// What this launch should open with.
enum class Greeting
{
    None,     ///< An ordinary launch. Say nothing.
    Tour,     ///< Nobody has used this copy yet.
    WhatsNew, ///< A version they have not seen.
};

/**
 * @brief Decide what to show.
 *
 * @param current   The running build's version.
 * @param lastSeen  The version recorded on the last launch; "" the first time.
 * @param tourDone  Whether the tour has been completed or dismissed.
 *
 * A fresh install gets the tour, not a changelog: a list of what changed
 * since a version they never ran is noise. An update gets the notes. Anyone
 * who has already seen this version gets neither, which is most launches and
 * is why this returns None by default rather than as an afterthought.
 *
 * A `lastSeen` NEWER than `current` — a downgrade, or a settings file carried
 * to an older install — is treated as already seen. Showing "what's new" for
 * changes that are not in the running build would be a lie.
 */
Greeting decideGreeting(const std::string &current, const std::string &lastSeen, bool tourDone);

/**
 * @brief Whether What's New offers the new tour (spec 031 FR-017).
 *
 * Once, to a learner who finished spec 023's tour, until it has been offered
 * or they have started the new one themselves. Never a start: an offer.
 */
bool offerNewTour(bool oldTourDone, bool alreadyOffered, bool newTourStarted);

/**
 * @brief The entries the reader has not seen, newest first.
 *
 * Everything newer than @p lastSeen and no newer than @p current, so a
 * person who skipped three releases reads all three, and a person running a
 * build older than the notes file is not told about releases they do not
 * have. Capped at @p max entries: past a certain point this is a changelog,
 * not a greeting, and the changelog is a file they can open.
 */
std::vector<Entry> entriesSince(const std::vector<Entry> &all, const std::string &lastSeen, const std::string &current,
                                std::size_t max = 4);

/// The notes compiled into this binary. Parsed once, on first call.
const std::vector<Entry> &embeddedNotes();

} // namespace KaiwaUI::Release
