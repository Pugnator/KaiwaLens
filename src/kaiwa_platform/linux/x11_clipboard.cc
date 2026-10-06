/// @file x11_clipboard.cc
/// @brief The clipboard on Linux: noticing a copy through XFixes (spec 026
/// T084, research R11; spec 032 T018).
///
/// A connection of its own asks XFixes to report every change of the
/// CLIPBOARD selection's owner, which is what a copy is on X11 and through
/// XWayland; pump() drains it without blocking and posts ClipboardChanged,
/// as Windows' clipboard listener does. Like Windows, a copy KaiwaLens makes
/// itself is reported too. The text is read on demand through GLFW, which
/// converts UTF8_STRING. A native Wayland window's copy reaches XWayland's
/// selection only when the compositor passes it on (KDE does so for the
/// focused client only): docs/LINUX.md says so; nothing here pretends.

#include "kaiwa/platform/clipboard.hh"
#include "linux_internal.hh"

#include <cstdint>
#include <GLFW/glfw3.h>
#include <X11/Xlib.h>
#include <X11/extensions/Xfixes.h>

#include "logger/log.hpp"

#include <mutex>
#include <string>

namespace Kaiwa::Platform
{

namespace
{
std::mutex g_mutex;
Display *g_display = nullptr;
::Window g_window = 0;
int32_t g_fixesEventBase = 0;
bool g_watching = false;
std::string g_reason = "not watching";

/// Open the watching connection and ask for owner changes. Under g_mutex.
bool startWatching()
{
    g_display = XOpenDisplay(nullptr);
    if (g_display == nullptr)
    {
        g_reason = "no X display to watch the clipboard on";
        return false;
    }
    int32_t errorBase = 0;
    if (XFixesQueryExtension(g_display, &g_fixesEventBase, &errorBase) == False)
    {
        g_reason = "the X server has no XFixes extension";
        XCloseDisplay(g_display);
        g_display = nullptr;
        return false;
    }
    // An unmapped input-only window: XFixes reports to a window, and this
    // one is never seen.
    g_window = XCreateWindow(g_display, DefaultRootWindow(g_display), 0, 0, 1, 1, 0, CopyFromParent, InputOnly, nullptr,
                             0, nullptr);
    const Atom clipboard = XInternAtom(g_display, "CLIPBOARD", False);
    XFixesSelectSelectionInput(g_display, g_window, clipboard, XFixesSetSelectionOwnerNotifyMask);
    XFlush(g_display);
    g_reason.clear();
    return true;
}

void stopWatching()
{
    if (g_display != nullptr)
    {
        XDestroyWindow(g_display, g_window);
        XCloseDisplay(g_display);
    }
    g_display = nullptr;
    g_window = 0;
}
} // namespace

namespace Clipboard
{
void watch(bool on)
{
    std::lock_guard lock(g_mutex);
    if (on == g_watching)
    {
        return;
    }
    if (on)
    {
        g_watching = startWatching();
        LOG_INFO("Clipboard: {}\n", g_watching ? "watching for copies (XFixes)" : g_reason);
    }
    else
    {
        stopWatching();
        g_watching = false;
        g_reason = "not watching";
    }
}

std::string text()
{
    // GLFW 3.4 reads the selection for any window, or none.
    const char *text = glfwGetClipboardString(nullptr);
    return text != nullptr ? std::string(text) : std::string();
}

ServiceState state()
{
    std::lock_guard lock(g_mutex);
    return g_watching ? ServiceState::Ready : ServiceState::Unavailable;
}
} // namespace Clipboard

void Linux::pumpClipboard()
{
    std::lock_guard lock(g_mutex);
    if (g_display == nullptr)
    {
        return;
    }
    bool changed = false;
    while (XPending(g_display) > 0)
    {
        XEvent event;
        XNextEvent(g_display, &event);
        changed = changed || event.type == g_fixesEventBase + XFixesSelectionNotify;
    }
    // Several owner changes in one frame are one copy to the application.
    if (changed)
    {
        post(ClipboardChanged{});
    }
}

ServiceChoice Linux::clipboardChoice()
{
    std::lock_guard lock(g_mutex);
    return {"Clipboard", "x11-xfixes", g_watching ? ServiceState::Ready : ServiceState::Unavailable,
            g_watching ? "watching CLIPBOARD's owner" : g_reason};
}

} // namespace Kaiwa::Platform
