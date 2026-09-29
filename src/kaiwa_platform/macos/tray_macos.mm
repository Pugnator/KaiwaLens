/// @file tray_macos.mm
/// @brief The menu bar icon on macOS, until it exists (spec 028 T011): no
/// icon, and notes go to the log. KaiwaLens is still reached through its
/// command line (--capture, --quit). Replaced by an NSStatusItem (T019).

#include "kaiwa/platform/tray.hh"
#include "macos_internal.hh"

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "the menu bar icon arrives on macOS with spec 028 T019";
}

namespace Tray
{
bool show(const std::string &, std::function<TrayMenu()>)
{
    LOG_INFO("Tray: {}\n", kReason);
    return false;
}

void setTooltip(const std::string &)
{
}

void notify(const std::string &title, const std::string &text)
{
    LOG_INFO("Tray: note not shown ({}): {}: {}\n", kReason, title, text);
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

void remove()
{
}
} // namespace Tray

ServiceChoice MacOS::trayChoice()
{
    return {"Tray", "none", Tray::state(), kReason};
}

} // namespace Kaiwa::Platform
