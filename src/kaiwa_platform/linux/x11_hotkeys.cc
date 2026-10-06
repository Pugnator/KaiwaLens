/// @file x11_hotkeys.cc
/// @brief Global hotkeys on X11 (spec 026 T058, research R6): a key grab
/// on the root window for each combo, on a connection and thread of the
/// service's own.
///
/// XCB rather than Xlib: each grab's error comes back on that grab's own
/// cookie, so a key another application holds (BadAccess) is known at
/// once and named, without the process-wide Xlib error handler GLFW also
/// uses. Caps Lock and Num Lock change the modifier state a press arrives
/// with, so every combo is grabbed four times - with neither, either, and
/// both - and a press is matched with them masked out.
///
/// On a Wayland session the grab is XWayland's and sees keys only while
/// an X window has focus; where the desktop offers the GlobalShortcuts
/// portal, Hotkeys dispatches to it (T075, portal_globalshortcuts.cc) and
/// the grab stays for desktops without one.

#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/platform.hh"
#include "linux_internal.hh"
#include "portal_globalshortcuts.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <xcb/xcb.h>

#include <atomic>
#include <chrono>
#include <map>
#include <mutex>
#include <poll.h>
#include <thread>
#include <unistd.h>
#include <vector>

namespace Kaiwa::Platform
{

namespace
{
constexpr uint32_t kNumLockKeysym = 0xFF7F; // XK_Num_Lock

struct Binding
{
    xcb_keycode_t keycode = 0;
    std::uint16_t modifiers = 0;
    std::string text;
};

std::mutex g_mutex;
xcb_connection_t *g_connection = nullptr;
xcb_window_t g_root = 0;
std::uint16_t g_numLock = 0;
std::map<int32_t, Binding> g_bindings;
std::string g_lastRefusal;
std::atomic<bool> g_ready{false};
int32_t g_wake[2] = {-1, -1};
/// Set while the listener runs. It is detached, as on Windows: a joinable
/// thread left for static destruction is std::terminate, and stop() may
/// never be reached on the way out.
std::atomic<bool> g_listening{false};

/// A Wayland session whose desktop offers the shortcuts portal.
bool usePortal()
{
    return session().session == SessionType::Wayland && session().portals.count("GlobalShortcuts") > 0;
}

std::uint16_t modifiersOf(std::uint8_t mods)
{
    std::uint16_t out = 0;
    out |= (mods & ModCtrl) ? XCB_MOD_MASK_CONTROL : 0;
    out |= (mods & ModAlt) ? XCB_MOD_MASK_1 : 0;
    out |= (mods & ModShift) ? XCB_MOD_MASK_SHIFT : 0;
    out |= (mods & ModSuper) ? XCB_MOD_MASK_4 : 0;
    return out;
}

/// The lock-key variants a press can arrive with.
std::vector<std::uint16_t> lockVariants()
{
    std::vector<std::uint16_t> out = {0, XCB_MOD_MASK_LOCK};
    if (g_numLock != 0)
    {
        out.push_back(g_numLock);
        out.push_back(static_cast<std::uint16_t>(g_numLock | XCB_MOD_MASK_LOCK));
    }
    return out;
}

/// Every keycode whose map holds @p keysym, first found wins.
xcb_keycode_t keycodeOf(uint32_t keysym)
{
    const xcb_setup_t *setup = xcb_get_setup(g_connection);
    const int32_t first = setup->min_keycode;
    const int32_t count = setup->max_keycode - setup->min_keycode + 1;
    xcb_get_keyboard_mapping_reply_t *mapping = xcb_get_keyboard_mapping_reply(
        g_connection,
        xcb_get_keyboard_mapping(g_connection, static_cast<xcb_keycode_t>(first), static_cast<std::uint8_t>(count)),
        nullptr);
    if (mapping == nullptr)
    {
        return 0;
    }
    const xcb_keysym_t *syms = xcb_get_keyboard_mapping_keysyms(mapping);
    const int32_t perCode = mapping->keysyms_per_keycode;
    xcb_keycode_t found = 0;
    for (int32_t code = 0; code < count && found == 0; ++code)
    {
        for (int32_t column = 0; column < perCode; ++column)
        {
            if (syms[code * perCode + column] == keysym)
            {
                found = static_cast<xcb_keycode_t>(first + code);
                break;
            }
        }
    }
    free(mapping);
    return found;
}

/// Which modifier bit Num Lock is on this keyboard (usually Mod2).
std::uint16_t numLockMask()
{
    const xcb_keycode_t numLock = keycodeOf(kNumLockKeysym);
    if (numLock == 0)
    {
        return 0;
    }
    xcb_get_modifier_mapping_reply_t *mapping =
        xcb_get_modifier_mapping_reply(g_connection, xcb_get_modifier_mapping(g_connection), nullptr);
    if (mapping == nullptr)
    {
        return 0;
    }
    const xcb_keycode_t *codes = xcb_get_modifier_mapping_keycodes(mapping);
    std::uint16_t mask = 0;
    for (int32_t modifier = 0; modifier < 8 && mask == 0; ++modifier)
    {
        for (int32_t i = 0; i < mapping->keycodes_per_modifier; ++i)
        {
            if (codes[modifier * mapping->keycodes_per_modifier + i] == numLock)
            {
                mask = static_cast<std::uint16_t>(1u << modifier);
                break;
            }
        }
    }
    free(mapping);
    return mask;
}

void ungrab(const Binding &binding)
{
    for (const std::uint16_t lock : lockVariants())
    {
        xcb_ungrab_key(g_connection, binding.keycode, g_root, static_cast<std::uint16_t>(binding.modifiers | lock));
    }
    xcb_flush(g_connection);
}

void listen()
{
    const int32_t fd = xcb_get_file_descriptor(g_connection);
    for (;;)
    {
        pollfd fds[2] = {{fd, POLLIN, 0}, {g_wake[0], POLLIN, 0}};
        if (::poll(fds, 2, -1) < 0)
        {
            continue;
        }
        if (fds[1].revents != 0)
        {
            g_listening.store(false);
            return;
        }
        while (xcb_generic_event_t *event = xcb_poll_for_event(g_connection))
        {
            if ((event->response_type & 0x7f) == XCB_KEY_PRESS)
            {
                const auto *press = reinterpret_cast<xcb_key_press_event_t *>(event);
                const std::uint16_t state =
                    press->state & static_cast<std::uint16_t>(~(XCB_MOD_MASK_LOCK | g_numLock)) &
                    (XCB_MOD_MASK_CONTROL | XCB_MOD_MASK_1 | XCB_MOD_MASK_SHIFT | XCB_MOD_MASK_4);
                std::lock_guard lock(g_mutex);
                for (const auto &[id, binding] : g_bindings)
                {
                    if (binding.keycode == press->detail && binding.modifiers == state)
                    {
                        post(HotkeyPressed{id, HotkeySource::Grab});
                        break;
                    }
                }
            }
            free(event);
        }
        if (xcb_connection_has_error(g_connection) != 0)
        {
            LOG_ERROR("Hotkeys: the X connection was lost\n");
            g_ready.store(false);
            g_listening.store(false);
            return;
        }
    }
}
} // namespace

namespace Hotkeys
{
void start()
{
    if (usePortal())
    {
        PortalShortcuts::start();
        return;
    }
    // A Wayland session without the GlobalShortcuts portal (GNOME before
    // 48): XWayland's key grabs fire only while one of our windows has
    // focus, so the learner has no shortcut that works over a video. Said
    // once (spec 032 T014); the grabs below are still made.
    static bool told = false;
    if (session().session == SessionType::Wayland && !told)
    {
        told = true;
        post(ServiceStateChanged{
            "Hotkeys", ServiceState::Unavailable,
            Refusal::withCode(Refusal::NoShortcutService,
                              "no GlobalShortcuts portal on this Wayland session; XWayland's key grabs work only "
                              "while a KaiwaLens window has focus")});
    }
    std::lock_guard lock(g_mutex);
    if (g_ready.load())
    {
        return;
    }
    int32_t screenNumber = 0;
    g_connection = xcb_connect(nullptr, &screenNumber);
    if (xcb_connection_has_error(g_connection) != 0)
    {
        xcb_disconnect(g_connection);
        g_connection = nullptr;
        g_lastRefusal = "cannot connect to the X server";
        LOG_INFO("Hotkeys: {}\n", g_lastRefusal);
        return;
    }
    xcb_screen_iterator_t screens = xcb_setup_roots_iterator(xcb_get_setup(g_connection));
    for (int32_t i = 0; i < screenNumber; ++i)
    {
        xcb_screen_next(&screens);
    }
    g_root = screens.data->root;
    g_numLock = numLockMask();
    if (::pipe(g_wake) != 0)
    {
        g_lastRefusal = "cannot make the listener's wake-up pipe";
        return;
    }
    g_ready.store(true);
    g_listening.store(true);
    std::thread(listen).detach();
    LOG_INFO("Hotkeys: X11 key grabs{}\n", session().session == SessionType::Wayland
                                               ? " through XWayland (seen only while an X window has focus)"
                                               : "");
}

bool bind(int32_t id, const Combo &combo)
{
    if (usePortal())
    {
        return PortalShortcuts::bind(id, combo);
    }
    std::lock_guard lock(g_mutex);
    if (!g_ready.load())
    {
        return false;
    }
    if (auto previous = g_bindings.find(id); previous != g_bindings.end())
    {
        ungrab(previous->second);
        g_bindings.erase(previous);
    }
    const uint32_t keysym = toX11Keysym(combo.key);
    const xcb_keycode_t keycode = keysym != 0 ? keycodeOf(keysym) : 0;
    if (keycode == 0)
    {
        g_lastRefusal = "this keyboard has no key for '" + combo.text + "'";
        return false;
    }
    Binding binding{keycode, modifiersOf(combo.modifiers), combo.text};
    std::vector<xcb_void_cookie_t> cookies;
    for (const std::uint16_t lockMask : lockVariants())
    {
        cookies.push_back(xcb_grab_key_checked(g_connection, 1, g_root,
                                               static_cast<std::uint16_t>(binding.modifiers | lockMask), keycode,
                                               XCB_GRAB_MODE_ASYNC, XCB_GRAB_MODE_ASYNC));
    }
    bool taken = false;
    for (const auto cookie : cookies)
    {
        if (xcb_generic_error_t *error = xcb_request_check(g_connection, cookie))
        {
            taken = taken || error->error_code == 10; // BadAccess: another client holds it
            free(error);
        }
    }
    if (taken)
    {
        ungrab(binding);
        g_lastRefusal = combo.text + " is already taken by another application";
        return false;
    }
    g_bindings[id] = binding;
    return true;
}

void unbind(int32_t id)
{
    if (usePortal())
    {
        PortalShortcuts::unbind(id);
        return;
    }
    std::lock_guard lock(g_mutex);
    if (auto found = g_bindings.find(id); found != g_bindings.end())
    {
        if (g_ready.load())
        {
            ungrab(found->second);
        }
        g_bindings.erase(found);
    }
}

void setDismissActive(bool active, int32_t id)
{
    // A global Escape is not the portal's to give (and would ask the
    // learner); after a capture the invisible overlay takes the keyboard
    // (presentOcrResult) and its own key callback dismisses.
    if (usePortal())
    {
        return;
    }
    if (active)
    {
        Combo escape;
        escape.key = Key::Escape;
        escape.text = "Escape";
        bind(id, escape);
    }
    else
    {
        unbind(id);
    }
}

std::string lastRefusal()
{
    if (usePortal())
    {
        return PortalShortcuts::lastRefusal();
    }
    std::lock_guard lock(g_mutex);
    return g_lastRefusal;
}

ServiceState state()
{
    if (usePortal())
    {
        return PortalShortcuts::state();
    }
    return g_ready.load() ? ServiceState::Ready : ServiceState::Unavailable;
}

void stop()
{
    if (usePortal())
    {
        PortalShortcuts::stop();
        return;
    }
    {
        std::lock_guard lock(g_mutex);
        if (!g_ready.load())
        {
            return;
        }
        for (const auto &[id, binding] : g_bindings)
        {
            ungrab(binding);
        }
        g_bindings.clear();
        const char wake = 'x';
        [[maybe_unused]] const ssize_t n = ::write(g_wake[1], &wake, 1);
    }
    // The listener only waits on the two descriptors; a second is plenty [H].
    for (int32_t i = 0; i < 100 && g_listening.load(); ++i)
    {
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    std::lock_guard lock(g_mutex);
    g_ready.store(false);
    xcb_disconnect(g_connection);
    g_connection = nullptr;
    ::close(g_wake[0]);
    ::close(g_wake[1]);
    g_wake[0] = g_wake[1] = -1;
}
} // namespace Hotkeys

ServiceChoice Linux::hotkeysChoice()
{
    if (usePortal())
    {
        const ServiceState state = PortalShortcuts::state();
        return {"Hotkeys", "portal-globalshortcuts", state,
                state == ServiceState::Refused || state == ServiceState::Unavailable
                    ? PortalShortcuts::lastRefusal()
                    : "GlobalShortcuts portal v" + std::to_string(session().portals.at("GlobalShortcuts"))};
    }
    if (session().session == SessionType::Wayland)
    {
        return {"Hotkeys", "x11-grab", Hotkeys::state(),
                "through XWayland, seen only while an X window has focus; this desktop offers no GlobalShortcuts "
                "portal"};
    }
    return {"Hotkeys", "x11-grab", Hotkeys::state(), Hotkeys::state() == ServiceState::Ready ? "" : "not started"};
}

} // namespace Kaiwa::Platform
