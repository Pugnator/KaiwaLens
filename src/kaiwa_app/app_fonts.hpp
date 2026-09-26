/**
 * @file app_fonts.hpp
 * @brief The bundled fonts, loaded the same way by every window that draws
 *        text: the OCR app, its popup host, the game and the UI test host.
 *
 * Noto Sans JP first - every reading and kanji the dictionaries hold - then
 * fonts/KaiwaFallback-Regular.ttf merged after it for what it lacks (Latin,
 * Greek and Cyrillic beyond it, symbols, math, a few other scripts and rare
 * kanji; tools/build_fallback_font.py), both rasterised by FreeType with
 * hinting (spec 025 T051: stb_truetype does not hint, and small text drew
 * with softer edges than a browser's). Both load through the glyph-alias
 * loader, so a character no font has and that has no ink - a thin space, a
 * direction mark - draws as the nothing it is.
 */
#pragma once

#include "imgui.h"

#include <cstdint>
#include <functional>
#include <span>

namespace KaiwaUI::Fonts
{

/// Called with the Japanese font's config and bytes before it is added:
/// the OCR app installs the font's vertical glyphs there
/// (JText::installVerticalFont).
using PrepareMain = std::function<void(ImFontConfig &config, std::span<const uint8_t> bytes)>;

/// Add the bundled fonts to @p atlas at @p size and return the font they
/// make (the Japanese font with the fallback merged into it).
ImFont *addBundled(ImFontAtlas *atlas, float size, const PrepareMain &prepareMain = {});

/// The Japanese font's bytes, for anything that reads its tables.
std::span<const uint8_t> japaneseFontBytes();

} // namespace KaiwaUI::Fonts
