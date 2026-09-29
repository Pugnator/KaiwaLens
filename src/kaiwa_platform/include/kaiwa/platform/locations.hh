/// @file locations.hh
/// @brief Where things live (spec 026 FR-011, spec 027, data-model.md
/// "LocationSet").
///
/// Windows: the roaming and local application data folders, in either
/// install mode, with the read-only resources in the program folder. Linux:
/// the XDG folders, with the resources inside the AppImage or under
/// /usr/share. macOS: the per-user Library folders, with the resources in
/// the bundle (spec 028). A build tree, on any system: everything beside the
/// binary - on macOS beside its bundle - so the developer loop does not
/// change.
#pragma once

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

enum class LocationRole
{
    Resources,  ///< read-only: the corpus seed, models, the CA bundle
    Config,     ///< config.yml
    Data,       ///< db/, the learner's own databases, downloaded dictionaries and models
    State,      ///< log.txt, metrics.*
    Cache,      ///< update staging
    CrashDumps, ///< the minidumps the program writes when it crashes
    Runtime     ///< the single-instance lock and the command socket
};

struct LocationInputs
{
    std::string appId;                   ///< "KaiwaLens" / "KotobaBattle"
    std::filesystem::path executableDir; ///< where the binary is
    /// Environment lookup, injected so the rules are testable.
    std::function<const char *(const char *)> getenv;
    bool windows = false;
    /// Windows' known folders (FOLDERID_RoamingAppData, FOLDERID_LocalAppData);
    /// empty elsewhere, or when Windows gave none.
    std::filesystem::path roamingAppData;
    std::filesystem::path localAppData;
    /// The build tree marks itself (a file beside the binary); an installed
    /// copy has none.
    bool devBuild = false;
    std::string uid; ///< for the /tmp fallback of Runtime
    bool macos = false;
    /// macOS's per-user temporary folder (confstr _CS_DARWIN_USER_TEMP_DIR),
    /// for Runtime; empty elsewhere.
    std::filesystem::path userTempDir;
};

/// The rule, pure: the folder a build tree keeps its files in, and where its
/// marker is looked for. The executable's own folder, except inside a macOS
/// bundle (`<name>.app/Contents/MacOS`), where it is the folder holding the
/// bundle: nothing is ever written inside one (spec 028 FR-009).
std::filesystem::path buildTreeFolder(const std::filesystem::path &executableDir);

/// The rule, pure: where @p role lives for @p in.
std::filesystem::path resolveLocation(LocationRole role, const LocationInputs &in);

/// The rule, pure: whether a copy described by @p in keeps its files apart
/// from its executable - every installed copy, on every system. Not a build
/// tree, where everything stays beside the binary, unless the binary is in a
/// macOS bundle: its folders are then beside the bundle, and the core must
/// be told them.
bool keepsFilesApart(const LocationInputs &in);

namespace Locations
{

/// Set up from the running process (call once, early).
void init(const std::string &appId);

/// Where @p role lives; created if missing (except Resources).
std::filesystem::path get(LocationRole role);

/// keepsFilesApart() for this process: whether the application must name
/// its folders to kaiwa_core. Usable before Platform::init, which the
/// applications call after they have started the core.
bool keepsFilesApart();

/// A file the application reads: from the old install folder while it is
/// still waiting to move (spec 027 FR-008), else from Data when a copy is
/// there (a downloaded dictionary replaces the seed), else from Resources.
std::filesystem::path readable(const std::filesystem::path &relative);

/// The files, relative to @p from, that are still in the old install
/// folder (Migration::runAtStart). readable() and coreFolders() answer the
/// old place for them until they move; an empty list clears it.
void setPending(const std::filesystem::path &from, const std::vector<std::filesystem::path> &relative);

/// What a shell names to kaiwa_core (KaiwaCoreConfig, spec 027 T006), the
/// same for every shell: all empty when this copy keeps nothing apart (a
/// build tree), and the core then derives everything from the executable's
/// folder.
struct CoreFolders
{
    std::string configFile;   ///< Config/config.yml
    std::string appDir;       ///< Data
    std::string resourcesDir; ///< Resources
    std::string modelsDir;    ///< Data/models: downloads; the shipped ones stay under Resources
    std::string stateDir;     ///< State
    /// Only while the move is not finished (spec 027 FR-008): the old
    /// folder's database, and the folder of its user database, when those
    /// files have not moved yet. Empty otherwise.
    std::string corpusPath;
    std::string userDataDir;
};
CoreFolders coreFolders();

/// `--log-session`'s lines (spec 027 T009): the install mode, and where
/// each role lives. Resolved only: nothing is created.
std::vector<std::string> describe();

} // namespace Locations

} // namespace Kaiwa::Platform
