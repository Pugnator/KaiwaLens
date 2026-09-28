/// @file locations.cc
/// @brief Where things live for the running process (spec 026 T029,
/// data-model.md "LocationSet"): resolveLocation's rule, fed from this
/// process. What the process is - its folder, a build tree or not - each
/// system says in processLocationInputs (win32/locations_win32.cc,
/// linux/locations_xdg.cc).

#include "locations_process.hpp"

#include <mutex>

namespace Kaiwa::Platform::Locations
{

namespace
{
namespace fs = std::filesystem;

std::mutex g_mutex;
LocationInputs g_inputs;
bool g_ready = false;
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
    // A downloaded copy replaces the bundled seed.
    fs::path downloaded = get(LocationRole::Data) / relative;
    std::error_code ec;
    if (fs::exists(downloaded, ec))
    {
        return downloaded;
    }
    return get(LocationRole::Resources) / relative;
}

CoreFolders coreFolders()
{
    if (!keepsFilesApart())
    {
        return {};
    }
    const fs::path data = get(LocationRole::Data);
    return {.configFile = (get(LocationRole::Config) / "config.yml").string(),
            .appDir = data.string(),
            .resourcesDir = get(LocationRole::Resources).string(),
            .modelsDir = (data / "models").string(),
            .stateDir = get(LocationRole::State).string()};
}

} // namespace Kaiwa::Platform::Locations
