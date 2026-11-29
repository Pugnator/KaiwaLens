#pragma once
/**
 * @file update_checker.hh
 * @brief Public API for checking application updates from kaiwalens.org.
 */

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// The core library's export marking (kaiwa_api.hh). This header had its
// own, empty off Windows - so on Linux these were hidden - and keyed on
// KAIWA_CORE_EXPORTS, which nothing defines (spec 026).
#include "kaiwa_api.hh"
#define UPDATE_API KAIWA_API

namespace Update
{

/**
 * Information about an available update, parsed from latest.json.
 */
struct UpdateInfo
{
    std::string version;        ///< e.g. "0.26"
    std::string url;            ///< Download URL for the ZIP
    std::string sha256;         ///< Expected SHA256 of the ZIP
    std::string releaseNotes;   ///< Human-readable release notes
    std::string minVersion;     ///< Minimum version that can run (force update)
    std::uint64_t sizeBytes{0}; ///< The installer's size; 0 when the manifest omits it
    bool updateAvailable{false};
    std::string error; ///< Non-empty if check failed
};

/**
 * Fetch latest.json from the configured update URL and compare against
 * the running version. Thread-safe and blocking, with a patient limit for
 * slow lines (Transfer::Kind::Request, dicts/transfer_timeouts.hh).
 *
 * @param currentVersion  The running app version (e.g. "0.25")
 * @param updateUrl       URL to latest.json
 * @param cancel          when set, the request stops within a second (an
 *                        application quitting joins the worker)
 * @return UpdateInfo with updateAvailable=true if a newer version exists
 */
UPDATE_API UpdateInfo checkForUpdate(const std::string &currentVersion, const std::string &updateUrl,
                                     const std::atomic<bool> *cancel = nullptr);

/**
 * Whether @p remoteVersion is an update for @p localVersion, by the order of
 * update/version.hh. Never when either is not a version or is a dev build.
 */
UPDATE_API bool isNewerVersion(const std::string &localVersion, const std::string &remoteVersion);

/**
 * Remove what an installer staging folder no longer needs.
 *
 * A verified installer is kept in <data root>/updates on purpose: an update
 * the user declines stays on disk, and the next launch asks again without
 * downloading it twice. Nothing ever removed one, though, so every version
 * the app was offered stayed for good, ~42 MB apiece.
 *
 * The rule: an installer for a version NEWER than @p runningVersion is
 * still on offer and stays. One for this version or older has been
 * installed or superseded - it is debris. An unfinished download
 * (`<installerPrefix><version>.exe.part`) follows the same rule, since
 * downloadFile resumes it; any other `*.part` goes. install.log stays: it
 * is small, and it is the only account of what the last update did.
 *
 * Only files named `<installerPrefix><version>.exe` or ending in `.part`
 * are ever touched; anything else in the folder is left alone. A file that
 * is still in use (the installer can outlive the app it relaunches) is
 * skipped and retried at the next start.
 *
 * @return Bytes removed.
 */
UPDATE_API std::uint64_t pruneInstallerStaging(const std::string &stagingDir, const std::string &installerPrefix,
                                               const std::string &runningVersion);

/**
 * Download @p url into @p destPath, verified.
 *
 * Writes destPath + ".part" first and renames only after the SHA256
 * matches, so a file at destPath is always complete and verified — the
 * discipline the corpus fetch established. Long-transfer safe: no
 * overall timeout, but a stalled line (no bytes for 60s) fails.
 *
 * Resumable (spec 017 T014): a failed or cancelled transfer keeps what
 * arrived in the .part, and the next call continues from there with a
 * Range request. It starts again from zero, once, when the server will not
 * continue or the continued file fails the checksum.
 *
 * @param url       What to fetch.
 * @param destPath  Final location (parent directories are created).
 * @param sha256    Expected hex digest; the rename gate.
 * @param progress  Optional 0..100 callback (-1 while size unknown).
 * @return Empty on success, else a one-line reason.
 */
UPDATE_API std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                                    const std::function<void(int32_t)> &progress);

/// The exact reason downloadFile returns when it was stopped through the
/// cancel flag, so a caller can tell "the user left" from "the network
/// failed" without parsing prose.
inline constexpr std::string_view kDownloadCancelled = "Download cancelled.";

/**
 * As above, with a cancellation flag. curl polls it from the progress
 * callback, so a transfer stops within one callback of *cancel becoming
 * true - a few hundred milliseconds on a live line, immediately on a stalled
 * one - and returns kDownloadCancelled. The .part stays, for the next call
 * to resume.
 *
 * This is what lets the application exit during a download without either
 * blocking on the worker for the rest of the transfer or destroying a
 * joinable std::thread, which is std::terminate.
 *
 * @param cancel  May be nullptr, which is the four-argument overload.
 */
UPDATE_API std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                                    const std::function<void(int32_t)> &progress, const std::atomic<bool> *cancel);

/// What a finished update check shows (spec 017 T022).
enum class CheckOutcome
{
    Prompt,      ///< a newer version: offer it
    UpToDate,    ///< a check the user asked for, answered: say so
    CheckFailed, ///< a check the user asked for, unanswered: say so
    Silent,      ///< a check at startup with nothing to offer, or failed: say nothing
};

/**
 * The rule, as a pure function so it can be tested without a window. A
 * check at startup speaks only to offer an update; one the user asked for
 * always answers.
 */
UPDATE_API CheckOutcome checkOutcome(bool manual, bool failed, bool updateAvailable);

/// What an Inno Setup log says about the install it records (spec 017 T016).
enum class InstallLogVerdict
{
    Succeeded,
    Failed,
    StillWriting, ///< the installer may still be running: judge it at a later start
};

/**
 * Setup writes "Installation process succeeded." only when it finished; a
 * failed, rolled-back or aborted install never does, so its absence is the
 * signal - once the log is complete. The installer relaunches the app from
 * its [Run] section, possibly before its last lines are written, so a log
 * without "Log closed." that was @p writtenRecently is not judged yet. An
 * old unclosed log is an installer that died.
 */
UPDATE_API InstallLogVerdict judgeInstallLog(std::string_view logText, bool writtenRecently);

} // namespace Update
