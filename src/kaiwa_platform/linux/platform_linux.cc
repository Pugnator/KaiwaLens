/// @file platform_linux.cc
/// @brief The boundary's lifetime on Linux (spec 026 T027): the session
/// read from the environment, GLFW told to use X11, and every service's
/// choice logged (FR-008).
///
/// On a Wayland session X11 means XWayland (research R2): it is where a
/// window can be placed at screen coordinates and kept above others, which
/// the popups need. GLFW would pick Wayland there by itself. Kotoba Battle
/// needs neither, so on a Wayland session without XWayland it is left to
/// GLFW's own choice.

#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/prompt.hh"
#include "kaiwa/platform/tray.hh"
#include "dbus.hh"
#include "linux_internal.hh"
#include "portal.hh"
#include "portal_globalshortcuts.hh"
#include "portal_screencast.hh"

#include <cstdint>
#include <GLFW/glfw3.h>
#include <X11/Xlib.h>

#include <algorithm>
#include <atomic>
#include <csignal>
#include <filesystem>
#include <format>
#include <string>
#include <vector>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
SessionProfile g_profile;
std::string g_appId;
std::atomic<bool> g_quitSignal{false};

void onQuitSignal(int32_t)
{
    g_quitSignal.store(true);
}

/// What the session bus says about this desktop (T057): a tray host, and
/// which portals it offers at which version. Nothing when there is no bus.
/// The first word to the portal is who we are (Registry.Register, FR-019):
/// it must come before any other portal call, and a desktop without the
/// Registry says so, which is only logged.
void askTheBus(SessionProfile &profile, const std::string &appId)
{
    DBus::Connection *bus = DBus::Connection::session();
    if (bus == nullptr)
    {
        return;
    }
    // The portal knows an application by its desktop entry's name: the
    // .deb's is org.kaiwalens.KaiwaLens.desktop; an AppImage writes
    // KaiwaLens.desktop (desktop_entry.cc). Without a match the portal
    // refuses, and GNOME then refuses the shortcuts too ("An app id is
    // required", field report 2026-09-29).
    const std::string desktopId = Linux::desktopEntryId(appId);
    std::string reason;
    profile.appRegistered = Portal::registerApp(*bus, desktopId, reason);
    if (profile.appRegistered)
    {
        LOG_INFO("Platform: registered with the portal as {}\n", desktopId);
    }
    else
    {
        LOG_INFO("Platform: the portal did not register {}: {}\n", desktopId, reason);
    }
    profile.trayHost = bus->nameHasOwner("org.kde.StatusNotifierWatcher");
    // The first call may start xdg-desktop-portal: a second is its budget [H].
    for (const char *name : {"ScreenCast", "GlobalShortcuts"})
    {
        const int64_t version =
            DBus::propertyInt(*bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                              (std::string("org.freedesktop.portal.") + name).c_str(), "version", 1000);
        if (version > 0)
        {
            profile.portals[name] = static_cast<int32_t>(version);
        }
    }
    const int64_t registry =
        DBus::propertyInt(*bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                          "org.freedesktop.host.portal.Registry", "version", 1000);
    if (registry > 0)
    {
        profile.portals["Registry"] = static_cast<int32_t>(registry);
    }
}
} // namespace

std::string Linux::xServerRelease()
{
    Display *display = XOpenDisplay(nullptr);
    if (display == nullptr)
    {
        return {};
    }
    const int32_t release = XVendorRelease(display);
    const std::string vendor = ServerVendor(display) != nullptr ? ServerVendor(display) : "";
    XCloseDisplay(display);
    // X.Org's scheme: major * 10^7 + minor * 10^5 + patch * 10^3 + snapshot.
    const int32_t major = release / 10000000;
    const int32_t minor = (release / 100000) % 100;
    const int32_t patch = (release / 1000) % 100;
    if (vendor.find("X.Org") == std::string::npos)
    {
        return std::format("{} {}", vendor, release);
    }
    // Since 2021 XWayland (and Xorg) carry their own version in minor.patch.
    return major == 1 ? std::format("{}.{}", minor, patch) : std::format("{}.{}.{}", major, minor, patch);
}

InitResult init(const Options &options)
{
    g_appId = options.appId;
    g_profile = profileFromEnvironment(Linux::environment);
    askTheBus(g_profile, options.appId);
    // Spec 032 T013: which XWayland, for a bug report; and the speech engine
    // (its voices are counted by --log-session, not at every start).
    if (g_profile.xwayland)
    {
        g_profile.xwaylandVersion = Linux::xServerRelease();
    }
    g_profile.speech = SpeechEngine::SpeechDispatcher;
    LOG_INFO("Platform: {} on Linux\n", options.appId);
    for (const auto &line : describe(g_profile))
    {
        LOG_INFO("Platform: {}\n", line);
    }

    if (const std::string reason = cannotRunReason(g_profile, options.overlay); !reason.empty())
    {
        // Logged here in English; the application tells the learner, in
        // their language, from the code (spec 032 T012).
        LOG_ERROR("Platform: {} cannot run: {}\n", options.appId, reason);
        return {false, std::string(cannotRunCode(g_profile, options.overlay)), reason};
    }
    if (options.overlay || g_profile.session != SessionType::Wayland || g_profile.xwayland)
    {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
    }

    // The session's SIGTERM at logout, and Ctrl+C in a terminal: the same
    // clean exit as the tray's Quit.
    (void)std::signal(SIGTERM, onQuitSignal);
    (void)std::signal(SIGINT, onQuitSignal);

    for (const auto &choice : services())
    {
        LOG_INFO("Platform: {}\n", describe(choice));
    }
    return {};
}

const SessionProfile &session()
{
    return g_profile;
}

std::vector<ServiceChoice> services()
{
    return {
        Linux::hotkeysChoice(),
        Linux::captureChoice(),
        Linux::overlayChoice(),
        Linux::displayChoice(),
        Linux::trayChoice(),
        Linux::clipboardChoice(),
        Linux::sessionLockChoice(),
        Linux::speechChoice(),
        // Numbers and dates follow the interface language (locale_posix.cc).
        {"Locale", "posix-builtin", ServiceState::Ready, {}},
        Posix::instanceChoice(),
        Posix::processChoice(),
        Linux::promptChoice(),
        Linux::locationsChoice(),
        // Every size built into the binary (cmake/embedded_icons.cmake).
        {"Icon", "embedded-rgba", ServiceState::Ready, {}},
    };
}

const std::string &Linux::appId()
{
    return g_appId;
}

std::string Linux::desktopEntryId(const std::string &appId)
{
    const std::string packaged = "org.kaiwalens." + appId;
    // The XDG data directories, as the desktop searches them.
    std::vector<std::filesystem::path> dirs;
    if (const char *home = Linux::environment("XDG_DATA_HOME"); home != nullptr && *home != '\0')
    {
        dirs.emplace_back(home);
    }
    else if (const char *user = Linux::environment("HOME"); user != nullptr)
    {
        dirs.push_back(std::filesystem::path(user) / ".local" / "share");
    }
    const char *system = Linux::environment("XDG_DATA_DIRS");
    std::string list = system != nullptr && *system != '\0' ? system : "/usr/local/share:/usr/share";
    for (std::size_t start = 0; start <= list.size();)
    {
        const std::size_t end = std::min(list.find(':', start), list.size());
        if (end > start)
        {
            dirs.emplace_back(list.substr(start, end - start));
        }
        start = end + 1;
    }
    std::error_code error;
    for (const auto &dir : dirs)
    {
        if (std::filesystem::exists(dir / "applications" / (packaged + ".desktop"), error))
        {
            return packaged;
        }
    }
    return appId;
}

void pump()
{
    Linux::dispatchSessionBus();
    Linux::dispatchSystemBus();
    Linux::pumpClipboard();
    if (g_profile.session == SessionType::Wayland)
    {
        // The portals' slow answers and quiet spells (spec 026 US4).
        PortalShortcuts::flush();
        PortalCapture::idle();
    }
    if (g_quitSignal.exchange(false))
    {
        LOG_INFO("Platform: asked to quit by a signal\n");
        post(QuitRequested{});
    }
}

void shutdown()
{
    PortalCapture::shutdown();
    Tray::remove();
}

} // namespace Kaiwa::Platform
