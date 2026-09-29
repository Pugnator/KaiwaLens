/**
 * @file scratch.hh
 * @brief One known place for transient download files, and the rules that
 *        empty it - including after a crash.
 *
 * Before this, downloads left debris in three places, each with its own
 * idea of cleanup and none of them surviving a crash:
 *
 *   - the source build wrote every archive to a GetTempFileNameA name
 *     straight in %TEMP% - `kai7F9C.tmp`, `kai2267.tmp` - and a build that
 *     died left them there: 587 MB from one run on 2026-09-19, still on
 *     disk four days later, under names nothing could ever find again;
 *   - the corpus download kept its 290 MB archive and 913 MB unpack beside
 *     the corpus, and deliberately left the unpack behind on failure "for
 *     the next attempt", which never used it;
 *   - the updater's installers accumulated one per version, for ever.
 *
 * Now every transient file lives under one fixed root, in a folder per
 * process:
 *
 *   <system temp>/KaiwaLens/<pid>/<job>-<n>/...
 *
 * and three rules empty it:
 *
 *   1. A Job removes its own folder when it ends - success, failure or
 *      exception alike, because it is a scope, not a code path.
 *   2. releaseMine() removes this process's folder at exit
 *      (kaiwaCoreShutdown), catching anything no Job owned.
 *   3. sweep() at startup (kaiwaCoreInit) removes the folder of every
 *      process that is no longer running. That is the crash rule: a
 *      process that died cannot clean up, so the next one does.
 *
 * Why a folder per process rather than one folder emptied wholesale: the
 * KaiwaLens install ships kaiwa_cli beside the application, the two can run
 * at once, and "delete everything at startup" would delete the other one's
 * download mid-flight. A folder whose process is alive is never touched.
 *
 * Deliberately NOT scratch, because they must outlive the process:
 * `<corpus>.pending` (a verified corpus waiting for the next start, see
 * published_corpus.hh) and a verified installer in updates/ (kept across a
 * declined update). Each of those has its own rule, stated where it lives.
 */

#pragma once

#include "kaiwa_api.hh"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>

namespace Scratch
{

/// `<system temp>/KaiwaLens`. Empty when the platform reports no usable
/// temp directory (an Android host without TMPDIR); every function below
/// then does nothing rather than inventing a location.
KAIWA_API std::filesystem::path root();

/// `root()/<this process id>`, created on first use.
KAIWA_API std::filesystem::path mine();

/**
 * @brief A folder for one job, removed with everything in it when this ends.
 *
 * While it lives, newFile() on the same thread puts files inside it. That
 * is how the dictionary compilers - which ask for temp files through
 * getTempFileName() deep inside their own code - end up in the right job
 * without every call site being rewritten. Nests: an inner Job's files go
 * to the inner folder, and the outer one is current again afterwards.
 *
 * Downloads happen on the thread that runs the job (no compiler starts its
 * own threads; checked 2026-09-23). A file requested from another thread
 * lands in mine() instead - still cleaned at exit and by the next sweep,
 * only later.
 */
class KAIWA_API Job
{
  public:
    explicit Job(std::string_view name);
    ~Job();

    Job(const Job &) = delete;
    Job &operator=(const Job &) = delete;

    /// Empty when there is no scratch root on this platform.
    const std::filesystem::path &path() const
    {
        return path_;
    }

  private:
    std::filesystem::path path_;
    const std::filesystem::path *previous_;
};

/// A new, empty, uniquely named file - in this thread's current Job, else
/// in mine(). Created empty because GetTempFileNameA, which this replaces,
/// created it, and downloadURL was written against that. Empty string when
/// no scratch location is available.
KAIWA_API std::string newFile(std::string_view prefix);

struct SweepReport
{
    /// Folders of dead processes that were removed.
    std::size_t folders = 0;
    std::uint64_t bytes = 0;
    /// Folders that could not be removed - a file still open somewhere.
    /// Left for the next start; never an error.
    std::size_t busy = 0;
};

/// Remove what processes that are no longer running left under @p under.
KAIWA_API SweepReport sweep(const std::filesystem::path &under);

/// sweep(root()). Once, at startup.
KAIWA_API SweepReport sweep();

/// Remove this process's folder and everything in it. At exit.
KAIWA_API void releaseMine();

} // namespace Scratch
