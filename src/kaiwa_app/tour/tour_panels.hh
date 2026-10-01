/**
 * @file tour_panels.hh
 * @brief The pretend desktop's own furniture (spec 031 T033-T035): the
 *        KaiwaLens icon where this system keeps it, its menu, the
 *        dictionary search and Settings - drawn with the real screens'
 *        words and painters, changing nothing real.
 */

#pragma once

#include "tour/tour_screen.hh"

namespace Tour
{

/// The bar the icon sits in, the icon, and its menu when open. Reports the
/// icon as part "tray.icon" and the menu's Settings as "tray.settings".
void drawTrayArea(const PretendScreen &screen, const Canvas &canvas, TrayPlace where, SceneGeometry &geometry,
                  std::vector<LearnerAct> &acts);

/// The pretend dictionary search: a field, and what the mock finds for it.
/// Reports the field as part "search.field".
void drawSearch(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                SceneGeometry &geometry, ScreenDrawState &state, std::vector<LearnerAct> &acts);

/// The pretend Settings: the theme, the reading-line switch, where the
/// dictionaries come from, and the shortcuts as the real Settings list them.
/// Reports the theme switch as part "settings.theme".
void drawSettings(const PretendScreen &screen, const Canvas &canvas, const ScreenContext &context,
                  SceneGeometry &geometry, ScreenDrawState &state, std::vector<LearnerAct> &acts);

} // namespace Tour
