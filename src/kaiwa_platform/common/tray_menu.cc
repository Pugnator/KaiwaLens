/// @file tray_menu.cc
/// @brief The tray menu model (spec 026, data-model.md "TrayMenu").

#include "kaiwa/platform/tray.hpp"

namespace Kaiwa::Platform
{

namespace
{
void collect(const std::vector<TrayItem> &items, std::vector<int> &out)
{
    for (const auto &item : items)
    {
        if (item.separator)
        {
            continue;
        }
        out.push_back(item.id);
        collect(item.submenu, out);
    }
}
} // namespace

std::vector<int> itemIds(const TrayMenu &menu)
{
    std::vector<int> ids;
    collect(menu.items, ids);
    return ids;
}

} // namespace Kaiwa::Platform
