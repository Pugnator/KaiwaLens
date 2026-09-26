/// @file unavailable_tray.cc
/// @brief The tray on Linux, until it exists (spec 026 T028): show()
/// says there is none, which is what the application already handles for
/// a desktop without a tray. Replaced by sni_tray.cc (T063); the menu
/// window for trayless desktops is T064.

#include "kaiwa/platform/tray.hpp"
#include "linux_internal.hpp"

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "the tray icon (StatusNotifierItem) arrives with spec 026 US3 (T063)";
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
    // No notification service yet either: the log keeps what would have
    // been shown.
    LOG_INFO("Tray: notification not shown ({}): {}\n", title, text);
}

ServiceState state()
{
    return ServiceState::Unavailable;
}

void remove()
{
}
} // namespace Tray

ServiceChoice Linux::trayChoice()
{
    return {"Tray", "none", Tray::state(), kReason};
}

} // namespace Kaiwa::Platform
