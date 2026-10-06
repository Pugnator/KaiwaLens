/// @file hotkeys_macos.mm
/// @brief Global shortcuts on macOS (spec 028 T031, research R8): Carbon's
/// RegisterEventHotKey.
///
/// It needs no permission: unlike an event tap or a global monitor, macOS
/// hands a registered hot key to its owner and to nobody else, so the
/// Accessibility ("keyboard access") prompt never appears. The press
/// arrives as a Carbon event on the main thread, through GLFW's own event
/// loop, and is posted as HotkeyPressed. The dismiss key (Escape while the
/// popups are up) is a second, temporary registration, as on X11.
///
/// Called on the main thread (startHotkeys, the overlay's dismiss request),
/// which is where Carbon's application event target lives.

#include "kaiwa/platform/hotkeys.hh"
#include "macos_internal.hh"

#import <Carbon/Carbon.h>

#include <cstdint>
#include <format>
#include <map>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr OSType kSignature = 'KWLN';

std::map<int32_t, EventHotKeyRef> g_bindings;
std::string g_lastRefusal;
EventHandlerRef g_handler = nullptr;

OSStatus onHotKey(EventHandlerCallRef, EventRef event, void *)
{
    EventHotKeyID pressed{};
    if (GetEventParameter(event, kEventParamDirectObject, typeEventHotKeyID, nullptr, sizeof pressed, nullptr,
                          &pressed) != noErr ||
        pressed.signature != kSignature)
    {
        return eventNotHandledErr;
    }
    post(HotkeyPressed{static_cast<int32_t>(pressed.id), HotkeySource::Carbon});
    return noErr;
}

void release(int32_t id)
{
    if (auto found = g_bindings.find(id); found != g_bindings.end())
    {
        UnregisterEventHotKey(found->second);
        g_bindings.erase(found);
    }
}
} // namespace

namespace Hotkeys
{
void start()
{
    if (g_handler != nullptr)
    {
        return;
    }
    const EventTypeSpec pressed{kEventClassKeyboard, kEventHotKeyPressed};
    if (const OSStatus status = InstallApplicationEventHandler(&onHotKey, 1, &pressed, nullptr, &g_handler);
        status != noErr)
    {
        g_handler = nullptr;
        g_lastRefusal = std::format("macOS would not deliver hot keys (status {})", status);
        LOG_INFO("Hotkeys: {}\n", g_lastRefusal);
        return;
    }
    LOG_INFO("Hotkeys: Carbon hot keys\n");
}

bool bind(int32_t id, const Combo &combo)
{
    if (g_handler == nullptr)
    {
        return false;
    }
    release(id);
    const uint32_t key = toMacKeyCode(combo.key);
    if (key == kNoMacKey)
    {
        g_lastRefusal = "a Mac keyboard has no key for '" + combo.text + "'";
        return false;
    }
    EventHotKeyRef ref = nullptr;
    const EventHotKeyID hotKeyId{kSignature, static_cast<UInt32>(id)};
    const OSStatus status = RegisterEventHotKey(key, toMacModifiers(combo.modifiers), hotKeyId,
                                                GetApplicationEventTarget(), 0, &ref);
    if (status != noErr)
    {
        // eventHotKeyExistsErr: another application registered it first.
        // macOS 15 and later also refuse a shortcut whose only modifiers are
        // Option, or Option and Shift (research R8).
        g_lastRefusal = status == eventHotKeyExistsErr
                            ? combo.text + " is already taken by another application"
                            : std::format("macOS refused {} (status {})", combo.text, status);
        LOG_INFO("Hotkeys: {}\n", g_lastRefusal);
        return false;
    }
    g_bindings[id] = ref;
    return true;
}

void unbind(int32_t id)
{
    release(id);
}

void setDismissActive(bool active, int32_t id)
{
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
    return g_lastRefusal;
}

ServiceState state()
{
    return g_handler != nullptr ? ServiceState::Ready : ServiceState::Unavailable;
}

void stop()
{
    for (const auto &[id, ref] : g_bindings)
    {
        UnregisterEventHotKey(ref);
    }
    g_bindings.clear();
    if (g_handler != nullptr)
    {
        RemoveEventHandler(g_handler);
        g_handler = nullptr;
    }
}
} // namespace Hotkeys

ServiceChoice MacOS::hotkeysChoice()
{
    // Carbon needs no permission and nothing to start before init: ready as
    // soon as the application asks (startHotkeys).
    return {"Hotkeys", "carbon-hotkey", ServiceState::Ready, g_lastRefusal};
}

} // namespace Kaiwa::Platform
