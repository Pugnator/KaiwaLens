#pragma once
/**
 * @file version.hh
 * @brief What a KaiwaLens version is, and which of two is newer: the one
 * comparison the update check and the what's-new screen both use
 * (docs/VERSIONING-AND-LAUNCH-PLAN.md, section 1).
 *
 * A version is `major.minor.patch`, then optionally `-beta.K` or `-rc.K`,
 * then optionally `-dev`:
 *
 *   0.93.10  <  0.99.0  <  1.0.0-beta.2  <  1.0.0-rc.1  <  1.0.0-rc.2  <  1.0.0  <  1.0.1
 *
 * The three numbers are compared first, as numbers. With the same numbers a
 * labelled version ranks below the one without (1.0.0-rc.9 < 1.0.0), beta
 * below rc, then by K. A `-dev` build ranks just below the same version
 * without it, and is never offered an update nor offered as one. One or two
 * numbers are read with the missing ones as 0 ("0.9" is 0.9.0), which is how
 * versions before 0.40 were written.
 *
 * Until this existed both comparisons read only dotted numbers and counted
 * anything else as 0, so 1.0.0-rc.1 read as 1.0.0.1 and ranked ABOVE 1.0.0:
 * a tester on a release candidate would never have been offered the release.
 */

#include "kaiwa_api.hh"

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Update
{

struct Version
{
    std::array<std::uint32_t, 3> numbers{};
    /// What comes before the release: none, beta or rc.
    enum class Stage : std::uint8_t
    {
        Beta,
        ReleaseCandidate,
        Release,
    };
    Stage stage = Stage::Release;
    std::uint32_t stageNumber = 0; ///< K in -rc.K; 0 for a release
    bool dev = false;              ///< built from a tree, not released
};

/// @p text as a version, or nothing when it is not one: whatever a server or
/// a hand-edited file says is read, never thrown on.
KAIWA_API std::optional<Version> parseVersion(std::string_view text);

/// -1, 0 or +1 by the order above.
KAIWA_API std::int32_t compareVersions(const Version &a, const Version &b);

/// The same for text. Something that is not a version ranks below every
/// version, and two such are equal, so a list holding one still sorts.
KAIWA_API std::int32_t compareVersions(std::string_view a, std::string_view b);

/// Whether @p text is a version built from a tree (`-dev`).
KAIWA_API bool isDevVersion(std::string_view text);

/// @p text without its `-dev` mark: the release a dev build was built
/// towards, for deciding which release notes it contains.
KAIWA_API std::string withoutDev(std::string_view text);

} // namespace Update
