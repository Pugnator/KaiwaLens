/// @file tray.hh
/// @brief The icon beside the clock and its menu (spec 026 R8,
/// data-model.md "TrayMenu").
#pragma once

#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

struct TrayItem
{
    int32_t id = 0;    ///< what TrayCommand carries back
    std::string label; ///< already in the interface language
    bool enabled = true;
    bool checkable = false;
    bool checked = false;
    bool separator = false; ///< a line; the other fields are ignored
    std::vector<TrayItem> submenu{};
};

struct TrayMenu
{
    std::vector<TrayItem> items;
};

/// Every item id in @p menu, depth first (tests; the dbusmenu layout).
std::vector<int32_t> itemIds(const TrayMenu &menu);

namespace Tray
{

/// Put the icon up. @p menu is asked for the menu each time it opens, on
/// the main thread, so the menu is always in the current language and says
/// what is true now. Choosing an item posts TrayCommand. False where the
/// desktop shows no tray: the application then offers the same menu in a
/// window (research R8).
bool show(const std::string &tooltip, std::function<TrayMenu()> menu);

/// The text shown when the pointer rests on the icon. Too long for the
/// system's limit: the end is cut, never the start (the name and version).
void setTooltip(const std::string &tooltip);

/// The icon shows that a mode is on (spec 067: the screen text mode) while
/// @p active, and the plain icon otherwise. The tooltip says which mode.
void setActive(bool active);

/// A short notification beside the icon.
void notify(const std::string &title, const std::string &text);

ServiceState state();
void remove();

} // namespace Tray

} // namespace Kaiwa::Platform
