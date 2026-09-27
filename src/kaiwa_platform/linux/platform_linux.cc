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

#include "kaiwa/platform/platform.hpp"
#include "kaiwa/platform/prompt.hpp"
#include "kaiwa/platform/tray.hpp"
#include "dbus.hpp"
#include "linux_internal.hpp"

#include <GLFW/glfw3.h>

#include <atomic>
#include <csignal>
#include <cstdlib>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
SessionProfile g_profile;
std::string g_appId;
std::atomic<bool> g_quitSignal{false};

void onQuitSignal(int)
{
    g_quitSignal.store(true);
}

/// What the session bus says about this desktop (T057): a tray host, and
/// which portals it offers at which version. Nothing when there is no bus.
void askTheBus(SessionProfile &profile)
{
    DBus::Connection *bus = DBus::Connection::session();
    if (bus == nullptr)
    {
        return;
    }
    profile.trayHost = bus->nameHasOwner("org.kde.StatusNotifierWatcher");
    // The first call may start xdg-desktop-portal: a second is its budget [H].
    for (const char *name : {"ScreenCast", "GlobalShortcuts"})
    {
        const long version =
            DBus::propertyInt(*bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                              (std::string("org.freedesktop.portal.") + name).c_str(), "version", 1000);
        if (version > 0)
        {
            profile.portals[name] = static_cast<int>(version);
        }
    }
    const long registry = DBus::propertyInt(*bus, "org.freedesktop.portal.Desktop", "/org/freedesktop/portal/desktop",
                                            "org.freedesktop.host.portal.Registry", "version", 1000);
    if (registry > 0)
    {
        profile.portals["Registry"] = static_cast<int>(registry);
    }
}
} // namespace

bool init(const Options &options)
{
    g_appId = options.appId;
    g_profile = profileFromEnvironment([](const char *name) { return std::getenv(name); });
    askTheBus(g_profile);
    LOG_INFO("Platform: {} on Linux\n", options.appId);
    for (const auto &line : describe(g_profile))
    {
        LOG_INFO("Platform: {}\n", line);
    }

    if (const std::string reason = cannotRunReason(g_profile, options.overlay); !reason.empty())
    {
        LOG_ERROR("Platform: {} cannot run: {}\n", options.appId, reason);
        Prompt::tell(options.appId, options.appId + " cannot run here: " + reason, Prompt::Kind::Error);
        return false;
    }
    if (options.overlay || g_profile.session != SessionType::Wayland || g_profile.xwayland)
    {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_X11);
    }

    // The session's SIGTERM at logout, and Ctrl+C in a terminal: the same
    // clean exit as the tray's Quit.
    std::signal(SIGTERM, onQuitSignal);
    std::signal(SIGINT, onQuitSignal);

    for (const auto &choice : services())
    {
        LOG_INFO("Platform: {}\n", describe(choice));
    }
    return true;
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
        Linux::instanceChoice(),
        Linux::processChoice(),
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

void pump()
{
    Linux::dispatchSessionBus();
    if (g_quitSignal.exchange(false))
    {
        LOG_INFO("Platform: asked to quit by a signal\n");
        post(QuitRequested{});
    }
}

void shutdown()
{
    Tray::remove();
}

} // namespace Kaiwa::Platform
