#pragma once
/**
 * @file update_checker.hpp
 * @brief Public API for checking application updates from kaiwalens.org.
 */

#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>

// The core library's export marking (kaiwa_api.hpp). This header had its
// own, empty off Windows - so on Linux these were hidden - and keyed on
// KAIWA_CORE_EXPORTS, which nothing defines (spec 026).
#include "kaiwa_api.hpp"
#define UPDATE_API KAIWA_API

namespace Update
{

/**
 * Information about an available update, parsed from latest.json.
 */
struct UpdateInfo
{
    std::string version;      ///< e.g. "0.26"
    std::string url;          ///< Download URL for the ZIP
    std::string sha256;       ///< Expected SHA256 of the ZIP
    std::string releaseNotes; ///< Human-readable release notes
    std::string minVersion;   ///< Minimum version that can run (force update)
    bool updateAvailable{false};
    std::string error; ///< Non-empty if check failed
};

/**
 * Fetch latest.json from the configured update URL and compare against
 * the running version. Thread-safe and blocking, with a patient limit for
 * slow lines (Transfer::Kind::Request, dicts/transfer_timeouts.hpp).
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
 * Compare two dotted version strings (e.g. "0.25" vs "0.26").
 * @return true if remoteVersion is strictly newer than localVersion.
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
 * installed or superseded - it is debris. Unfinished downloads (`*.part`)
 * go whatever their version. install.log stays: it is small, and it is the
 * only account of what the last update did.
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
 * @param url       What to fetch.
 * @param destPath  Final location (parent directories are created).
 * @param sha256    Expected hex digest; the rename gate.
 * @param progress  Optional 0..100 callback (-1 while size unknown).
 * @return Empty on success, else a one-line reason.
 */
UPDATE_API std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                                    const std::function<void(int)> &progress);

/// The exact reason downloadFile returns when it was stopped through the
/// cancel flag, so a caller can tell "the user left" from "the network
/// failed" without parsing prose.
inline constexpr std::string_view kDownloadCancelled = "Download cancelled.";

/**
 * As above, with a cancellation flag. curl polls it from the progress
 * callback, so a transfer stops within one callback of *cancel becoming
 * true - a few hundred milliseconds on a live line, immediately on a stalled
 * one - and returns kDownloadCancelled with no .part file left behind.
 *
 * This is what lets the application exit during a download without either
 * blocking on the worker for the rest of the transfer or destroying a
 * joinable std::thread, which is std::terminate.
 *
 * @param cancel  May be nullptr, which is the four-argument overload.
 */
UPDATE_API std::string downloadFile(const std::string &url, const std::string &destPath, const std::string &sha256,
                                    const std::function<void(int)> &progress, const std::atomic<bool> *cancel);

} // namespace Update
