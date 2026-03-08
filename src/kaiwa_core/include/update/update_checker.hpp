#pragma once
/**
 * @file update_checker.hpp
 * @brief Public API for checking application updates from kaiwalens.org.
 */

#include <string>

#ifdef _WIN32
#ifdef KAIWA_CORE_EXPORTS
#define UPDATE_API __declspec(dllexport)
#else
#define UPDATE_API __declspec(dllimport)
#endif
#else
#define UPDATE_API
#endif

namespace Update
{

    /**
     * Information about an available update, parsed from latest.json.
     */
    struct UpdateInfo
    {
        std::string version;       ///< e.g. "0.26"
        std::string url;           ///< Download URL for the ZIP
        std::string sha256;        ///< Expected SHA256 of the ZIP
        std::string releaseNotes;  ///< Human-readable release notes
        std::string minVersion;    ///< Minimum version that can run (force update)
        bool updateAvailable{false};
        std::string error;         ///< Non-empty if check failed
    };

    /**
     * Fetch latest.json from the configured update URL and compare against
     * the running version. Thread-safe, blocking HTTP call (~5s timeout).
     *
     * @param currentVersion  The running app version (e.g. "0.25")
     * @param updateUrl       URL to latest.json
     * @return UpdateInfo with updateAvailable=true if a newer version exists
     */
    UPDATE_API UpdateInfo checkForUpdate(const std::string &currentVersion,
                                         const std::string &updateUrl);

    /**
     * Compare two dotted version strings (e.g. "0.25" vs "0.26").
     * @return true if remoteVersion is strictly newer than localVersion.
     */
    UPDATE_API bool isNewerVersion(const std::string &localVersion,
                                    const std::string &remoteVersion);

} // namespace Update
