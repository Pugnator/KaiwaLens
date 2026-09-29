/// @file hotkeys_macos.mm
/// @brief Global shortcuts on macOS, until they exist (spec 028 T011): every
/// binding is refused with the task that brings them, so the shortcut
/// section and the session report say why, and --capture still works.
/// Replaced by Carbon's RegisterEventHotKey (T031).

#include "kaiwa/platform/hotkeys.hh"
#include "macos_internal.hh"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "global shortcuts arrive on macOS with spec 028 T031";
}

namespace Hotkeys
{
void start()
{
}

bool bind(int, const Combo &)
{
    return false;
}

void unbind(int)
{
}

void setDismissActive(bool, int)
{
}

std::string lastRefusal()
{
    return kReason;
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

void stop()
{
}
} // namespace Hotkeys

ServiceChoice MacOS::hotkeysChoice()
{
    return {"Hotkeys", "none", Hotkeys::state(), kReason};
}

} // namespace Kaiwa::Platform
