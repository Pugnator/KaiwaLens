/// @file tray_menu.cc
/// @brief The tray menu model (spec 026, data-model.md "TrayMenu").

#include "kaiwa/platform/tray.hh"
#include <cstdint>

namespace Kaiwa::Platform
{

namespace
{
void collect(const std::vector<TrayItem> &items, std::vector<int32_t> &out)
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

std::vector<int32_t> itemIds(const TrayMenu &menu)
{
    std::vector<int32_t> ids;
    collect(menu.items, ids);
    return ids;
}

} // namespace Kaiwa::Platform
