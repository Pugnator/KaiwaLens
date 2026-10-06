/// @file migration.hh
/// @brief Moving a learner's files out of the old install folder (spec 027
/// US3, FR-008/FR-009/FR-015, research R3/R5, data-model.md "MoveRecord").
///
/// Before spec 027 everything lived beside kaiwa_app.exe. On the first start
/// of a new version, the learner's files - the databases and downloaded
/// dictionaries, the match logs, the learning progress, the settings -
/// move to their roles' folders. A file is deleted from the old place only
/// after its copy is verified; one that cannot move stays, is read from the
/// old place meanwhile, and is tried again at the next start.
#pragma once

#include "kaiwa/platform/locations.hh"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace Kaiwa::Platform::Migration
{

/// One file to move.
struct Item
{
    std::filesystem::path relative; ///< under the old folder: db/corpus.db3
    LocationRole role;              ///< the role it moves to
    std::filesystem::path target;   ///< where it goes
};

struct Plan
{
    std::filesystem::path from; ///< the old install folder
    std::vector<Item> items;    ///< sorted by relative path
};

/// Where each role lives in the new layout.
using Targets = std::function<std::filesystem::path(LocationRole)>;

/// Whether a downloaded model bundle @p candidate is newer than the one the
/// program ships, @p shipped: the same bundle name with a higher -rN
/// revision. Anything else is not, and stays behind: a download can be made
/// again, while an older one moved in would hide the newer shipped models.
bool isNewerModelStamp(const std::string &candidate, const std::string &shipped);

/// What to move from @p legacyDir (read from the folder): db/**,
/// matchlog/**, learn_progress.txt, imgui.ini, config.yml when the
/// settings folder is elsewhere, and models/** only when its
/// models_version.txt is newer than @p shippedModelStamp. Never the logs,
/// updates/, Dump/ or the program's own files. A file already in its place
/// is left out.
Plan plan(const std::filesystem::path &legacyDir, const Targets &to, const std::string &shippedModelStamp);

struct Result
{
    int32_t moved = 0;                               ///< files in their new place
    int32_t pending = 0;                             ///< files still in the old place
    std::vector<std::filesystem::path> pendingFiles; ///< relative, as in the plan
    std::vector<std::string> reasons;                ///< "<file>: <why>", one per pending file
    std::vector<std::string> steps;                  ///< FR-015's log lines, for the shell to log
    bool finished = true;                            ///< nothing pending
    bool announce = false;                           ///< the one-time note is due (true once)
};

/// Carry out @p plan, resuming from and writing @p record (migration.json).
[[nodiscard]] Result run(const Plan &plan, const std::filesystem::path &record);

/// The old install folder of @p appId on this system, or empty: on Windows
/// the one the new installer recorded (HKCU\Software\<App>\Legacy), else
/// %APPDATA%\<App> when it still holds a db folder. Empty on Linux.
std::filesystem::path legacyDir(const std::string &appId);

/// Whether to tell the learner, once, that the old copy of @p appId is
/// still installed: its installer could not remove it (the approval was
/// declined) and it is still there. True once; false on Linux.
bool takeOldCopyNotice(const std::string &appId);

/// All of it for this process, after Locations::init: the old folder, the
/// plan against Locations' folders, the run, and Locations told which files
/// are still in the old place. Nothing in a build tree.
Result runAtStart(const std::string &appId);

} // namespace Kaiwa::Platform::Migration
