/// @file unavailable_hotkeys.cc
/// @brief Global hotkeys on Linux, until they exist (spec 026 T028):
/// every bind is refused with the reason, never pretended (FR-007).
/// Replaced by x11_hotkeys.cc (T058) and portal_globalshortcuts.cc (T075).

#include "kaiwa/platform/hotkeys.hpp"
#include "linux_internal.hpp"

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "global hotkeys on Linux arrive with spec 026 US3 (X11 key grabs, T058) and US4 "
                                "(the shortcuts portal, T075)";
}

namespace Hotkeys
{
void start()
{
    LOG_INFO("Hotkeys: {}\n", kReason);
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

ServiceChoice Linux::hotkeysChoice()
{
    return {"Hotkeys", "none", Hotkeys::state(), kReason};
}

} // namespace Kaiwa::Platform
