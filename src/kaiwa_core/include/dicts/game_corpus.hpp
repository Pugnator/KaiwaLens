/**
 * @file game_corpus.hpp
 * @brief The published corpora: how each is built, and how one is fetched.
 *
 * Two artifacts are published, from the same source corpus on a desktop:
 *
 *   makeGameCorpus   - trimmed to what the games read (~195 MB), for the
 *                      standalone game and the phone.
 *   makeReaderCorpus - the whole thing (871 MB, 277 MB compressed), for
 *                      KaiwaLens, which reads every table the trimmer cuts.
 *
 * fetchPublishedCorpus downloads either one: it is the manifest URL that
 * decides which, and both shells provision through it.
 *
 * The full corpus is ~720 MB because it serves an OCR reading tool: every
 * JMdict gloss language, every Tatoeba sentence and its Russian
 * translations, raw KanjiVG SVG, morphology. A game shell needs a fraction
 * of that, and on mobile the difference decides whether the app ships at
 * all — so the trimming happens here, on a desktop or in CI, and the phone
 * only ever downloads the result. Nothing compiles dictionaries on a phone.
 *
 * Every cut below is a measured one, not a guess; the numbers in the
 * comments come from the real corpus this was developed against.
 */

#pragma once

#include "kaiwa_api.hpp"

#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace DictManagement
{

struct GameCorpusOptions
{
    /**
     * @brief Sentences kept per indexed word (0 = keep all).
     *
     * The single biggest lever. The corpus averages ~40 sentences per word;
     * the games sample a handful and stop. Keeping 12 (best examples first)
     * costs no vocabulary coverage — all ~29k indexed words survive — and
     * cascades into the sentence and translation tables.
     */
    int sentencesPerWord = 12;
    /// Drop non-English glosses. 70% of GLOSS is German/Dutch/Hungarian/…,
    /// and the app only ever displays English (gloss_by_id hardcodes it).
    bool englishGlossesOnly = true;
    /// Blank KanjiVG's raw SVG column (38 MB): the games draw from the
    /// parsed stroke table. The column stays so the schema is identical.
    bool dropRawSvg = true;
    /**
     * @brief Tatoeba ids that must survive the cap, whatever it says.
     *
     * The level-filtered modes need sentences where nearly every word is
     * N5/N4, and those are rare — a few hundred in a quarter-million. Which
     * sentences those are cannot be decided in SQL: the test counts
     * TOKENIZER tokens (particles included), and a plain-SQL approximation
     * over the index table picks a different, largely disjoint set — it
     * measured 142 survivors where the real rig found 13. So the caller
     * tokenizes and says; kaiwa_cli --make-game-corpus does this.
     */
    std::vector<std::uint32_t> protectSentences;
};

struct GameCorpusResult
{
    bool ok = false;
    std::string error;
    std::uint64_t sourceBytes = 0;
    std::uint64_t outputBytes = 0;
};

/**
 * @brief Write a game-sized copy of @p sourcePath to @p destPath.
 *
 * The source is opened read-only and never modified. @p destPath is
 * overwritten if it exists. @p progress, when set, receives one line per
 * step for CLI reporting.
 */
KAIWA_API GameCorpusResult makeGameCorpus(const std::string &sourcePath, const std::string &destPath,
                                          const GameCorpusOptions &options = {},
                                          const std::function<void(const std::string &)> &progress = {});

/**
 * @brief The reader's corpus: everything, verified, as one file.
 *
 * Deliberately NOT a trim. The OCR reader queries what the game trimmer
 * removes - raw KanjiVG SVG for the stroke widget, UniDic for segmentation
 * and pitch accent, Russian Tatoeba translations - so the one shape that
 * is provably right is the shape the application builds for itself. The
 * artifact is a snapshot of a corpus this machine compiled, not a
 * derivation of it, and there is nothing to keep in step with the
 * reader's queries as they change.
 *
 * Measured on the corpus this was developed against: 871.3 MB, unchanged
 * by VACUUM (no free pages to reclaim), 277.4 MB gzipped. The cuts the
 * trimmer would allow here are real but small - unlinked Tatoeba English
 * and Russian sentences, ~126 MB of payload, which is roughly 40 MB of
 * download - and each one is a new way for a published corpus to be
 * missing something a future query needs.
 */
struct ReaderCorpusResult
{
    bool ok = false;
    std::string error;
    std::uint64_t sourceBytes = 0;
    std::uint64_t outputBytes = 0;
    /**
     * @brief Dictionaries the source corpus does not hold.
     *
     * Non-empty means nothing was written. A corpus published with a
     * dictionary missing is worse than no corpus at all: every install
     * that downloads it is silently degraded, in a way that looks like an
     * application bug rather than a packaging mistake, and the fix is
     * another 277 MB download for everyone who already has it.
     */
    std::vector<std::string> missing;
};

/**
 * @brief Write a verified, publishable copy of @p sourcePath to @p destPath.
 *
 * Refuses rather than publishes when the source is incomplete: see
 * ReaderCorpusResult::missing. Otherwise VACUUM INTO, which yields a clean
 * single file with no WAL to lose and a consistent snapshot even though
 * the source may be open elsewhere.
 *
 * user_version is deliberately left alone. The game corpus marks itself
 * curated (1000+) so the reader's index self-healing cannot undo its
 * trimming; this corpus IS the untrimmed shape, so healing is exactly
 * what should happen when a later version adds an index.
 */
KAIWA_API ReaderCorpusResult makeReaderCorpus(const std::string &sourcePath, const std::string &destPath,
                                              const std::function<void(const std::string &)> &progress = {});

struct CorpusFetch
{
    bool ok = false;
    std::string error;
    std::string path;    ///< The installed corpus, when ok.
    std::string version; ///< Manifest version that was installed.
    /// Staged, not installed: ok, verified, and waiting beside the corpus
    /// for settleCorpusFiles at the next start. See CorpusInstall.
    bool pending = false;
};

/**
 * @brief When a fetched corpus replaces the one on disk.
 *
 * `Now` renames it into place at once - right for a caller that has not
 * opened the corpus yet: the command line, a shell provisioning before its
 * first query.
 *
 * `AtNextStart` never touches the live file. It leaves the verified corpus
 * beside it as `<corpus>.pending`, and settleCorpusFiles puts it in
 * place when the application next starts, before anything opens it.
 *
 * That second mode exists because the first cannot work under a running
 * reader. Measured 2026-09-23: with KaiwaLens holding its corpus open, the
 * replace was refused thirty times, the copy fallback then wrote every one
 * of the 913,539,072 bytes - and every reader still found an empty corpus,
 * because the old database's -wal and -shm were held open by other
 * connections and SQLite applied them on top of the new file. Right bytes,
 * unreadable corpus. Closing one connection did not help; there is more
 * than one, and the next feature adds another.
 */
enum class CorpusInstall
{
    Now,
    AtNextStart,
};

/// Where a staged corpus waits: @p destPath + ".pending".
KAIWA_API std::string pendingCorpusPath(const std::string &destPath);

struct PendingCorpusInstall
{
    /// A staged corpus was there to install.
    bool attempted = false;
    bool ok = false;
    std::string error;
};

/**
 * @brief Settle the files beside the corpus. Call before ANYTHING opens it.
 *
 * Two jobs, both of which need the corpus closed, which only a starting
 * process can guarantee:
 *
 * An unfinished unpack, `<corpus>.part`, is removed. It is written beside
 * the corpus rather than in the download scratch because it becomes the
 * staged corpus by a rename, and a rename across volumes is a 913 MB copy
 * - but that puts it outside the scratch's own cleanup, so a download that
 * died mid-unpack left it there for good. Every exit path of the fetch
 * removes it now; this is for the exits that never ran.
 *
 * A staged corpus, `<corpus>.pending`, is put in place. The old corpus
 * goes AND its -wal and -shm - the half that actually
 * broke the in-place install - and refuses to proceed while any of the
 * three survives, because a new corpus beside an old WAL is the unreadable
 * state this whole mechanism exists to avoid. Retries for several seconds
 * first: "Restart now" starts this process while the previous one is still
 * letting go of its files.
 *
 * On failure the staged file is kept, so the next start tries again. Does
 * nothing, and says so via `attempted`, when nothing is staged.
 *
 * @param patience How long to keep retrying while the old files are held.
 *        Ten seconds covers a previous process finishing its shutdown;
 *        tests pass less so a deliberate refusal does not cost them ten.
 */
KAIWA_API PendingCorpusInstall settleCorpusFiles(const std::string &destPath,
                                                 std::chrono::milliseconds patience = std::chrono::milliseconds(10000));

/**
 * @brief Download the corpus @p manifestUrl names and install it at @p destPath.
 *
 * The counterpart to the builders above: those cut an artifact on a
 * desktop, this one fetches it. Every shell provisions through here - the
 * game, the phone and the reader - and none of them compiles a dictionary;
 * only the manifest URL differs.
 *
 * Verifies the SHA-256 the manifest declares BEFORE decompressing: a
 * truncated SQLite file does not announce itself, it fails strangely
 * later, deep inside a game.
 *
 * @param progress Receives (stage, percent); percent is -1 when unknown.
 * @param cancelled Polled during the transfer; returning true aborts.
 *
 * Blocking — network and disk. Call from a worker thread.
 */
KAIWA_API CorpusFetch fetchPublishedCorpus(const std::string &manifestUrl, const std::string &destPath,
                                           const std::function<void(const std::string &, int)> &progress = {},
                                           const std::function<bool()> &cancelled = {},
                                           CorpusInstall install = CorpusInstall::Now);

} // namespace DictManagement
