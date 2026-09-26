/// @file tray.hpp
/// @brief The icon beside the clock and its menu (spec 026 R8,
/// data-model.md "TrayMenu").
#pragma once

#include "kaiwa/platform/events.hpp"

#include <string>
#include <vector>

namespace Kaiwa::Platform
{

struct TrayItem
{
    int id = 0;        ///< what TrayCommand carries back
    std::string label; ///< already in the interface language
    bool enabled = true;
    bool checkable = false;
    bool checked = false;
    bool separator = false; ///< a line; the other fields are ignored
    std::vector<TrayItem> submenu;
};

struct TrayMenu
{
    std::string tooltip;
    std::vector<TrayItem> items;
};

/// Every item id in @p menu, depth first (tests; the dbusmenu layout).
std::vector<int> itemIds(const TrayMenu &menu);

namespace Tray
{

/// Put the icon up with @p menu. Choosing an item posts TrayCommand.
/// Unavailable where the desktop shows no tray: the application then
/// offers the same menu in a window (R8).
bool show(const TrayMenu &menu);
void update(const TrayMenu &menu);

/// A short notification beside the icon.
void notify(const std::string &title, const std::string &text);

ServiceState state();
void remove();

} // namespace Tray

} // namespace Kaiwa::Platform
