/// @file menu_window.hpp
/// @brief KaiwaLens's tray menu as a window of its own (spec 026 T064,
/// research R8): for desktops that show no tray icons - Fedora's GNOME as
/// installed - and for `kaiwa_app --menu`.
///
/// The same entries as the tray (KaiwaTray::buildMenu), each doing the
/// same thing (KaiwaTray::onCommand).
#pragma once

namespace KaiwaMenu
{

/// Show the window. @p becauseNoTray: say, once per run, that it stands in
/// for a tray this desktop does not have.
void open(bool becauseNoTray);

/// Draw it: KaiwaMode::Menu.
void draw();

} // namespace KaiwaMenu
