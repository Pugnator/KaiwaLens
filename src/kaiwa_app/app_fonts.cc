/**
 * @file app_fonts.cc
 * @brief The bundled fonts and how they are loaded (see app_fonts.hh).
 */

#include "app_fonts.hh"

#include "jtext/glyph_alias_loader.hh"
#include "metrics/profiler.hh"
#include "misc/freetype/imgui_freetype.h"

#define INCBIN_PREFIX font_
#include "../kaiwa_core/cpp/incbin.h"
#include <cstdint>

INCBIN(FontNotoSans, "fonts/NotoSansJP-Regular.ttf");
INCBIN(FontFallback, "fonts/KaiwaFallback-Regular.ttf");

namespace KaiwaUI::Fonts
{
namespace
{

/// FreeType's full hinting (the autohinter: the bundled fonts carry no
/// hinting instructions). Measured on the quality page against Chrome
/// (tests/data/jtext/quality.html, spec 025 T051), solid edge pixels at
/// 11/13/16/21 px: stb_truetype 16.5/17.1/23.2/29.6%, light hinting
/// 23.2/21.9/26.9/28.5%, full 31.5/27.5/30.6/30.2%, Chrome 15.7/24.0/30.9/42.3%
/// - full matches or passes Chrome up to 16 px, where ruby, the strip and
/// small popups are, with the shapes intact and ink within 3-8%.
constexpr uint32_t kHinting = 0;

} // namespace

std::span<const uint8_t> japaneseFontBytes()
{
    return {font_FontNotoSansData, font_FontNotoSansSize};
}

ImFont *addBundled(ImFontAtlas *atlas, float size, const PrepareMain &prepareMain)
{
    RECORD_CALL();
    // Both through the glyph-alias loader; the bytes are the embedded ones,
    // which AddFont copies (FontDataOwnedByAtlas false).
    const std::span<const uint8_t> japanese = japaneseFontBytes();
    const std::span<const uint8_t> fallback(font_FontFallbackData, font_FontFallbackSize);

    ImFontConfig main;
    main.FontDataOwnedByAtlas = false;
    main.FontLoaderFlags = kHinting;
    JText::useGlyphAliases(main, japanese, {});
    if (prepareMain)
    {
        prepareMain(main, japanese);
    }
    ImFont *font = atlas->AddFontFromMemoryTTF(const_cast<uint8_t *>(japanese.data()),
                                               static_cast<int32_t>(japanese.size()), size, &main);

    ImFontConfig rest;
    rest.MergeMode = true;
    rest.FontDataOwnedByAtlas = false;
    rest.FontLoaderFlags = kHinting;
    JText::useGlyphAliases(rest, fallback, {});
    atlas->AddFontFromMemoryTTF(const_cast<uint8_t *>(fallback.data()), static_cast<int32_t>(fallback.size()), size,
                                &rest);
    return font;
}

} // namespace KaiwaUI::Fonts
