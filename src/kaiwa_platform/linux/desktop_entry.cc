/// @file desktop_entry.cc
/// @brief An AppImage's own desktop entry and icons (spec 026 FR-019,
/// T042). No window is involved, so this lives in kaiwa_platform_core and
/// tst_desktop_entry.cc drives it with a temporary home.

#include "desktop_entry.hpp"

#include <cstdlib>
#include <fstream>
#include <mutex>
#include <sstream>

namespace Kaiwa::Platform
{

namespace Linux
{

namespace
{
namespace fs = std::filesystem;

/// A string value as the specification escapes it: \\ for a backslash.
std::string escapeString(const std::string &text)
{
    std::string out;
    for (const char c : text)
    {
        if (c == '\\')
        {
            out += "\\\\";
        }
        else if (c == '\n')
        {
            out += "\\n";
        }
        else if (c == '\t')
        {
            out += "\\t";
        }
        else
        {
            out += c;
        }
    }
    return out;
}

std::string readFile(const fs::path &path)
{
    std::ifstream in(path, std::ios::binary);
    std::ostringstream text;
    text << in.rdbuf();
    return text.str();
}

/// Write @p text to @p path through a temporary file, so a crash leaves
/// either the old file or the new one.
bool writeFile(const fs::path &path, const std::string &text, std::string &error)
{
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    const fs::path temp = path.string() + ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        out << text;
        if (!out)
        {
            error = "cannot write " + temp.string();
            return false;
        }
    }
    fs::rename(temp, path, ec);
    if (ec)
    {
        error = "cannot replace " + path.string() + ": " + ec.message();
        fs::remove(temp, ec);
        return false;
    }
    return true;
}

fs::path entryPath(const std::string &appId, const fs::path &home)
{
    return home / "applications" / (appId + ".desktop");
}
} // namespace

std::string quoteExec(const std::string &path)
{
    // Inside double quotes the specification reserves ", `, $ and \, each
    // escaped with a backslash; % starts a field code and is doubled.
    std::string quoted = "\"";
    for (const char c : path)
    {
        if (c == '"' || c == '`' || c == '$' || c == '\\')
        {
            quoted += '\\';
            quoted += c;
        }
        else if (c == '%')
        {
            quoted += "%%";
        }
        else
        {
            quoted += c;
        }
    }
    quoted += '"';
    // And the whole value is a string, whose own escaping doubles every
    // backslash once more.
    return escapeString(quoted);
}

std::string renderDesktopEntry(const Desktop::AppInfo &app, const std::string &appImage)
{
    std::string categories;
    for (const auto &category : app.categories)
    {
        categories += category + ";";
    }
    std::string text = "[Desktop Entry]\n"
                       "Type=Application\n"
                       "Name=" +
                       escapeString(app.name) + "\n";
    if (!app.genericName.empty())
    {
        text += "GenericName=" + escapeString(app.genericName) + "\n";
    }
    if (!app.comment.empty())
    {
        text += "Comment=" + escapeString(app.comment) + "\n";
    }
    text += "Exec=" + quoteExec(appImage) + "\n";
    // A deleted AppImage hides its entry instead of leaving a dead one.
    text += "TryExec=" + escapeString(appImage) + "\n";
    text += "Icon=" + app.id + "\n";
    text += "Terminal=false\n";
    if (!categories.empty())
    {
        text += "Categories=" + categories + "\n";
    }
    // The windows' class and app id are set to the same name, so the dock
    // groups them under this entry.
    text += "StartupWMClass=" + app.id + "\n";
    // Written by the application itself: remove() deletes only these.
    text += "X-KaiwaLens-Generated=true\n";
    return text;
}

std::filesystem::path dataHome(const std::function<const char *(const char *)> &getenv)
{
    const char *xdg = getenv ? getenv("XDG_DATA_HOME") : nullptr;
    if (xdg != nullptr && xdg[0] == '/')
    {
        return xdg;
    }
    const char *home = getenv ? getenv("HOME") : nullptr;
    return fs::path(home != nullptr && *home != '\0' ? home : "/tmp") / ".local" / "share";
}

Desktop::Result integrate(const Desktop::AppInfo &app, const std::string &appImage, const fs::path &appDir,
                          const fs::path &home, std::string &error)
{
    std::error_code ec;
    bool changed = false;
    bool existed = false;

    const fs::path entry = entryPath(app.id, home);
    if (fs::exists(entry, ec) && readFile(entry).find("X-KaiwaLens-Generated=true") == std::string::npos)
    {
        // Not ours: a package's, or the learner's own. Left as it is.
        error = entry.string() + " was not written by the application; left in place";
        return Desktop::Result::Unchanged;
    }

    // The icons the image carries, every size it has.
    const fs::path shipped = appDir / "usr" / "share" / "icons" / "hicolor";
    if (fs::is_directory(shipped, ec))
    {
        for (const auto &size : fs::directory_iterator(shipped, ec))
        {
            const fs::path from = size.path() / "apps" / (app.id + ".png");
            if (!fs::exists(from, ec))
            {
                continue;
            }
            const fs::path to = home / "icons" / "hicolor" / size.path().filename() / "apps" / (app.id + ".png");
            if (fs::exists(to, ec) && readFile(to) == readFile(from))
            {
                continue;
            }
            if (!writeFile(to, readFile(from), error))
            {
                return Desktop::Result::Failed;
            }
            changed = true;
        }
    }

    const std::string text = renderDesktopEntry(app, appImage);
    if (fs::exists(entry, ec))
    {
        existed = true;
        if (readFile(entry) != text)
        {
            if (!writeFile(entry, text, error))
            {
                return Desktop::Result::Failed;
            }
            changed = true;
        }
    }
    else
    {
        if (!writeFile(entry, text, error))
        {
            return Desktop::Result::Failed;
        }
        changed = true;
    }
    if (!changed)
    {
        return Desktop::Result::Unchanged;
    }
    return existed ? Desktop::Result::Updated : Desktop::Result::Written;
}

bool removeIntegration(const std::string &appId, const fs::path &home, std::string &error)
{
    std::error_code ec;
    const fs::path entry = entryPath(appId, home);
    if (fs::exists(entry, ec) && readFile(entry).find("X-KaiwaLens-Generated=true") == std::string::npos)
    {
        // Someone else's file under our name - a package's, or the learner's
        // own edit that dropped the marker: not ours to delete.
        error = entry.string() + " was not written by the application; left in place";
        return false;
    }
    fs::remove(entry, ec);
    const fs::path icons = home / "icons" / "hicolor";
    if (fs::is_directory(icons, ec))
    {
        for (const auto &size : fs::directory_iterator(icons, ec))
        {
            fs::remove(size.path() / "apps" / (appId + ".png"), ec);
        }
    }
    return !fs::exists(entry, ec);
}

} // namespace Linux

// ── Desktop: the running AppImage ────────────────────────────────────

namespace Desktop
{

namespace
{
std::mutex g_mutex;
std::string g_error;

const char *environment(const char *name)
{
    return std::getenv(name);
}
} // namespace

bool applies()
{
    const char *image = std::getenv("APPIMAGE");
    const char *appDir = std::getenv("APPDIR");
    return image != nullptr && image[0] == '/' && appDir != nullptr && appDir[0] == '/';
}

Result ensure(const AppInfo &app)
{
    const char *image = std::getenv("APPIMAGE");
    const char *appDir = std::getenv("APPDIR");
    if (image == nullptr || image[0] != '/' || appDir == nullptr || appDir[0] != '/')
    {
        return Result::NotApplicable;
    }
    std::string error;
    const Result result = Linux::integrate(app, image, appDir, Linux::dataHome(environment), error);
    std::lock_guard lock(g_mutex);
    g_error = error;
    return result;
}

bool remove(const std::string &appId)
{
    std::string error;
    const bool removed = Linux::removeIntegration(appId, Linux::dataHome(environment), error);
    std::lock_guard lock(g_mutex);
    g_error = error;
    return removed;
}

std::string lastError()
{
    std::lock_guard lock(g_mutex);
    return g_error;
}

} // namespace Desktop

} // namespace Kaiwa::Platform
