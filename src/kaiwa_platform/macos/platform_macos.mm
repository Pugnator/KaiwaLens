/// @file platform_macos.mm
/// @brief The boundary's lifetime on macOS (spec 028 T011): the session
/// profile, and every service's choice logged (spec 026 FR-008).
///
/// A developer build, not a release (spec 028). Services arrive one task at
/// a time; until then each says so in the log and the session report.

#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/tray.hh"
#include "../posix/posix_internal.hh"
#include "macos_internal.hh"

#import <AppKit/AppKit.h>

#include <cstdint>
#include <GLFW/glfw3.h>

#include <atomic>
#include <csignal>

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
} // namespace

InitResult init(const Options &options)
{
    g_appId = options.appId;
    g_profile = SessionProfile{};
    g_profile.system = System::MacOS;
    g_profile.session = SessionType::MacOS;
    g_profile.trayHost = true; // the menu bar is always there

    // KaiwaLens, as on Windows, has no taskbar (Dock) button and no menus of
    // its own: the Accessory policy (T018, FR-008). Set before GLFW starts,
    // which would otherwise make an unbundled program a Regular one with a
    // menu bar; the bundle says the same with LSUIElement. A regular window
    // application keeps GLFW's defaults. Other threads reach the main thread
    // through the main dispatch queue, which glfwPollEvents drains.
    if (options.overlay)
    {
        [NSApplication sharedApplication];
        [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];
        glfwInitHint(GLFW_COCOA_MENUBAR, GLFW_FALSE);
    }
    LOG_INFO("Platform: {} on macOS\n", options.appId);
    for (const auto &line : describe(g_profile))
    {
        LOG_INFO("Platform: {}\n", line);
    }

    // Ctrl+C in a terminal, and a `kill`: the same clean exit as Quit.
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
        MacOS::hotkeysChoice(),
        MacOS::captureChoice(),
        MacOS::overlayChoice(),
        MacOS::displayChoice(),
        MacOS::trayChoice(),
        MacOS::clipboardChoice(),
        MacOS::sessionLockChoice(),
        MacOS::speechChoice(),
        // Numbers and dates follow the interface language (posix/locale_posix.cc).
        {"Locale", "posix-builtin", ServiceState::Ready, {}},
        Posix::instanceChoice(),
        Posix::processChoice(),
        MacOS::promptChoice(),
        MacOS::locationsChoice(),
        // The bundle carries the icon; nothing is set per window.
        {"Icon", "bundle-icns", ServiceState::Ready, {}},
    };
}

const std::string &MacOS::appId()
{
    return g_appId;
}

void pump()
{
    MacOS::pumpClipboard();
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
