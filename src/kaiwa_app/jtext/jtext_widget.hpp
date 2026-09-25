/**
 * @file jtext_widget.hpp
 * @brief The ImGui side of JText: draws a Layout and makes every word an
 *        item (spec 025, contracts/jtext-widget.md).
 *
 * Word i is an ImGui item with ID GetID("###w<i>") under PushID(id), so a
 * test addresses it as `**\/###w<i>` whatever its text, its language or where
 * it landed. Hover and click are reported per word, for actionable words
 * only; pin state and stepping position are the caller's.
 */
#pragma once

#include "jtext_layout.hpp"

#include "imgui.h"

#include <optional>
#include <vector>

namespace JText
{

struct ScreenRect
{
    int token = 0;
    ImVec2 min{};
    ImVec2 max{};
};

/// What one draw() reported.
struct Interaction
{
    int hovered = -1;                    ///< Token under the pointer, -1 for none.
    int clicked = -1;                    ///< Token clicked this frame, -1 for none.
    std::vector<ScreenRect> screenRects; ///< Every word's rectangles in screen pixels.
};

/// The measure the widget uses: the current ImGui font.
Measure measureWithCurrentFont();

/// Draws @p layout of @p tokens at the cursor (or at @p origin, in screen
/// pixels), registering each word as an item. Advances the cursor by the
/// layout's size when drawing at the cursor.
Interaction draw(const char *id, const Layout &layout, const std::vector<Token> &tokens,
                 std::optional<ImVec2> origin = std::nullopt);

} // namespace JText
