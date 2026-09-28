/// @file locations.cc
/// @brief Where things live for the running process (spec 026 T029,
/// data-model.md "LocationSet"): resolveLocation's rule, fed from this
/// process. What the process is - its folder, a build tree or not - each
/// system says in processLocationInputs (win32/locations_win32.cc,
/// linux/locations_xdg.cc).

#include "locations_process.hpp"

#include "kaiwa/platform/install.hpp"

#include <algorithm>
#include <mutex>

namespace Kaiwa::Platform::Locations
{

namespace
{
namespace fs = std::filesystem;

const char *roleName(LocationRole role)
{
    switch (role)
    {
    case LocationRole::Resources:
        return "resources";
    case LocationRole::Config:
        return "config";
    case LocationRole::Data:
        return "data";
    case LocationRole::State:
        return "state";
    case LocationRole::Cache:
        return "cache";
    case LocationRole::CrashDumps:
        return "crash dumps";
    case LocationRole::Runtime:
        return "runtime";
    }
    return "?";
}

std::mutex g_mutex;
LocationInputs g_inputs;
bool g_ready = false;
fs::path g_pendingFrom;
std::vector<fs::path> g_pending; // lexically normal, relative

bool isPending(const fs::path &relative)
{
    const fs::path normal = relative.lexically_normal();
    return std::ranges::find(g_pending, normal) != g_pending.end();
}
} // namespace

void init(const std::string &appId)
{
    std::lock_guard lock(g_mutex);
    g_inputs = processLocationInputs(appId);
    g_ready = true;
}

std::filesystem::path get(LocationRole role)
{
    std::lock_guard lock(g_mutex);
    if (!g_ready)
    {
        return {};
    }
    const fs::path path = resolveLocation(role, g_inputs);
    if (role != LocationRole::Resources)
    {
        std::error_code ec;
        fs::create_directories(path, ec);
    }
    return path;
}

bool keepsFilesApart()
{
    std::lock_guard lock(g_mutex);
    return g_ready && Kaiwa::Platform::keepsFilesApart(g_inputs);
}

std::filesystem::path readable(const std::filesystem::path &relative)
{
    {
        std::lock_guard lock(g_mutex);
        if (isPending(relative))
        {
            return g_pendingFrom / relative; // still in the old install folder
        }
    }
    // A downloaded copy replaces the bundled seed.
    fs::path downloaded = get(LocationRole::Data) / relative;
    std::error_code ec;
    if (fs::exists(downloaded, ec))
    {
        return downloaded;
    }
    return get(LocationRole::Resources) / relative;
}

std::vector<std::string> describe()
{
    std::lock_guard lock(g_mutex);
    if (!g_ready)
    {
        return {"locations: not set up"};
    }
    std::vector<std::string> lines{std::string("install: ") + Install::name(Install::mode()),
                                   std::string("can approve elevation: ") + (Install::canApprove() ? "yes" : "no")};
    for (auto role : {LocationRole::Resources, LocationRole::Config, LocationRole::Data, LocationRole::State,
                      LocationRole::Cache, LocationRole::CrashDumps})
    {
        lines.push_back(std::string("location ") + roleName(role) + ": " + resolveLocation(role, g_inputs).string());
    }
    return lines;
}

void setPending(const std::filesystem::path &from, const std::vector<std::filesystem::path> &relative)
{
    std::lock_guard lock(g_mutex);
    g_pendingFrom = from;
    g_pending.clear();
    for (const auto &path : relative)
    {
        g_pending.push_back(path.lexically_normal());
    }
}

CoreFolders coreFolders()
{
    if (!keepsFilesApart())
    {
        return {};
    }
    const fs::path data = get(LocationRole::Data);
    CoreFolders folders{.configFile = (get(LocationRole::Config) / "config.yml").string(),
                        .appDir = data.string(),
                        .resourcesDir = get(LocationRole::Resources).string(),
                        .modelsDir = (data / "models").string(),
                        .stateDir = get(LocationRole::State).string(),
                        .corpusPath = {},
                        .userDataDir = {}};
    // Files that have not moved yet are used where they are (FR-008): the
    // program never runs as if a learner who has data had none.
    std::lock_guard lock(g_mutex);
    if (isPending("config.yml"))
    {
        folders.configFile = (g_pendingFrom / "config.yml").string();
    }
    if (isPending("db/corpus.db3"))
    {
        folders.corpusPath = (g_pendingFrom / "db" / "corpus.db3").string();
    }
    if (isPending("db/userdict.db3"))
    {
        folders.userDataDir = (g_pendingFrom / "db").string();
    }
    return folders;
}

} // namespace Kaiwa::Platform::Locations
