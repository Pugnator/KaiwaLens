/// @file tray.hh
/// @brief What KaiwaLens puts in its tray menu, and what each entry does
/// (spec 026 T018: the icon itself is the platform's).
#pragma once

#include "kaiwa/platform/tray.hh"

#include <cstdint>
#include <string>

namespace KaiwaTray
{

/// The menu, in the current interface language, as it is right now.
Kaiwa::Platform::TrayMenu buildMenu();

/// Do what entry @p id says.
void onCommand(int32_t id);

/// The tooltip: the name and running version, then @p status when there is one.
std::string tooltip(const std::string &status);

} // namespace KaiwaTray
