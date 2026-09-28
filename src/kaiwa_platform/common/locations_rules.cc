/// @file locations_rules.cc
/// @brief Where each kind of file lives, as a pure rule (spec 026 FR-011,
/// spec 027 T004, data-model.md "LocationSet").

#include "kaiwa/platform/locations.hpp"

namespace Kaiwa::Platform
{

namespace
{
namespace fs = std::filesystem;

/// An XDG variable's value, or @p fallback: the specification says a
/// relative path in one is invalid and must be ignored.
fs::path xdg(const LocationInputs &in, const char *variable, const fs::path &fallback)
{
    const char *value = in.getenv ? in.getenv(variable) : nullptr;
    if (value != nullptr && *value != '\0')
    {
        const fs::path path(value);
        if (path.is_absolute() || (value[0] == '/'))
        {
            return path;
        }
    }
    return fallback;
}

fs::path home(const LocationInputs &in)
{
    const char *value = in.getenv ? in.getenv("HOME") : nullptr;
    return value != nullptr && *value != '\0' ? fs::path(value) : fs::path("/tmp");
}

/// The read-only resources: inside the AppImage when it runs as one, else
/// the usr/share beside the binary's usr/bin (an extracted or packaged copy).
fs::path resources(const LocationInputs &in)
{
    const char *appdir = in.getenv ? in.getenv("APPDIR") : nullptr;
    if (appdir != nullptr && *appdir != '\0')
    {
        return fs::path(appdir) / "usr" / "share" / "kaiwalens";
    }
    return in.executableDir.parent_path() / "share" / "kaiwalens";
}

/// The application's own folder in a Windows known folder; the program
/// folder when Windows gave none (processLocationInputs logs why), where
/// the old layout kept everything.
fs::path known(const fs::path &folder, const LocationInputs &in)
{
    return folder.empty() ? in.executableDir : folder / in.appId;
}

/// Windows, either install mode: the settings roam with the account;
/// the rest stays on this machine.
fs::path onWindows(LocationRole role, const LocationInputs &in)
{
    fs::path local = known(in.localAppData, in); // not const: returned, so moved
    switch (role)
    {
    case LocationRole::Resources:
        return in.executableDir;
    case LocationRole::Config:
        return known(in.roamingAppData, in);
    case LocationRole::Data:
        return local;
    case LocationRole::State:
        return local / "logs";
    case LocationRole::Cache:
        return local / "updates";
    case LocationRole::CrashDumps:
        return local / "crashdumps";
    case LocationRole::Runtime:
        // The single-instance lock is a named mutex; nothing lives here.
        return local;
    }
    return local;
}
} // namespace

bool keepsFilesApart(const LocationInputs &in)
{
    return !in.devBuild;
}

std::filesystem::path resolveLocation(LocationRole role, const LocationInputs &in)
{
    // A build tree, on any system: beside the executable, as always.
    if (!keepsFilesApart(in))
    {
        if (role == LocationRole::Cache)
        {
            return in.executableDir / "updates";
        }
        if (role == LocationRole::CrashDumps)
        {
            return in.executableDir / "crashdumps";
        }
        return in.executableDir;
    }
    if (in.windows)
    {
        return onWindows(role, in);
    }

    const fs::path h = home(in);
    switch (role)
    {
    case LocationRole::Resources:
        return resources(in);
    case LocationRole::Config:
        return xdg(in, "XDG_CONFIG_HOME", h / ".config") / in.appId;
    case LocationRole::Data:
        return xdg(in, "XDG_DATA_HOME", h / ".local" / "share") / in.appId;
    case LocationRole::State:
        return xdg(in, "XDG_STATE_HOME", h / ".local" / "state") / in.appId;
    case LocationRole::Cache:
        return xdg(in, "XDG_CACHE_HOME", h / ".cache") / in.appId / "updates";
    case LocationRole::CrashDumps:
        return xdg(in, "XDG_STATE_HOME", h / ".local" / "state") / in.appId / "crashdumps";
    case LocationRole::Runtime:
    {
        const char *runtime = in.getenv ? in.getenv("XDG_RUNTIME_DIR") : nullptr;
        if (runtime != nullptr && runtime[0] == '/')
        {
            return fs::path(runtime) / in.appId;
        }
        return fs::path("/tmp") / (in.appId + "-" + in.uid);
    }
    }
    return in.executableDir;
}

} // namespace Kaiwa::Platform
