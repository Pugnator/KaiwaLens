/**
 * @file glyph_alias_loader.cc
 * @brief ImGui's stock FreeType loader, plus glyphs reached by alias and
 *        ink-less characters the font lacks (spec 025, research R12, T051).
 */

#include "glyph_alias_loader.hh"

#include "metrics/profiler.hh"

#include "imgui_internal.h"
#include "misc/freetype/imgui_freetype.h"

#include <cstdint>
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_ADVANCES_H
#include FT_SYNTHESIS_H

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace JText
{
namespace
{

/// One copy of a font's bytes in an atlas: its aliases (shared by every
/// copy of the same font) and a FreeType face of its own, for the widths of
/// the spaces it lacks - the stock loader's face is private to it, and the
/// main window and the popup host each hold a copy of the bytes. Rendering an
/// aliased glyph is the stock loader's: since ImGui 1.93 it is asked for a
/// glyph index, not a character, and an alias is just an index.
struct AliasSource
{
    const std::vector<std::pair<uint32_t, uint16_t>> *aliases = nullptr; ///< sorted by codepoint
    FT_Face face = nullptr;
};

FT_Library library()
{
    static FT_Library lib = []
    {
        FT_Library l = nullptr;
        FT_Init_FreeType(&l);
        return l;
    }();
    return lib;
}

/// Which font: its size and a hash of its table directory (every table's
/// tag, checksum, offset and length). Not the bytes' address - AddFont
/// copies bytes it does not own (imgui_draw.cpp, ImMemdup), so the pointer
/// the caller had never reaches the loader - and not the config's, which
/// moves as the atlas's source vector grows.
uint64_t fontIdentity(const void *data, int32_t size)
{
    const auto *bytes = static_cast<const uint8_t *>(data);
    const int32_t tables = size >= 6 ? (bytes[4] << 8) | bytes[5] : 0;
    const int32_t directory = std::min(size, 12 + 16 * tables);
    constexpr uint64_t fnvOffset = 1469598103934665603ULL;
    constexpr uint64_t fnvPrime = 1099511628211ULL;
    uint64_t hash = fnvOffset ^ static_cast<uint64_t>(size);
    for (int32_t i = 0; i < directory; ++i)
    {
        hash = (hash ^ bytes[i]) * fnvPrime;
    }
    return hash;
}

/// Aliases by font identity, as useGlyphAliases registered them.
std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, uint16_t>>> &aliasesByFont()
{
    static std::unordered_map<uint64_t, std::vector<std::pair<uint32_t, uint16_t>>> map;
    return map;
}

/// The loader's own data of a font source -> our source: the lookup is per
/// glyph, the hash once per source. Not the font bytes' address: since ImGui
/// 1.92.6 the atlas no longer copies bytes it does not own, so two atlases
/// that load the same bytes would share one entry.
std::unordered_map<const void *, AliasSource> &byCopy()
{
    static std::unordered_map<const void *, AliasSource> map;
    return map;
}

const ImFontLoader *stock()
{
    return ImGuiFreeType::GetFontLoader();
}

AliasSource *sourceOf(const ImFontConfig *src)
{
    auto it = byCopy().find(src->FontLoaderData);
    if (it == byCopy().end())
    {
        AliasSource source;
        const auto aliases = aliasesByFont().find(fontIdentity(src->FontData, src->FontDataSize));
        source.aliases = aliases == aliasesByFont().end() ? nullptr : &aliases->second;
        it = byCopy().emplace(src->FontLoaderData, source).first;
    }
    return it->second.face != nullptr ? &it->second : nullptr;
}

/// The glyph an alias stands for, 0 when @p codepoint is no alias.
int32_t aliasGlyph(const AliasSource &source, ImWchar codepoint)
{
    if (source.aliases == nullptr)
    {
        return 0;
    }
    const auto &aliases = *source.aliases;
    const auto it = std::lower_bound(aliases.begin(), aliases.end(), static_cast<uint32_t>(codepoint),
                                     [](const std::pair<uint32_t, uint16_t> &a, uint32_t c) { return a.first < c; });
    return it != aliases.end() && it->first == static_cast<uint32_t>(codepoint) ? it->second : 0;
}

bool srcInit(ImFontAtlas *atlas, ImFontConfig *src)
{
    if (!stock()->FontSrcInit(atlas, src))
    {
        return false;
    }
    auto it = byCopy().find(src->FontLoaderData);
    if (it == byCopy().end())
    {
        sourceOf(src);
        it = byCopy().find(src->FontLoaderData);
    }
    AliasSource &source = it->second;
    if (source.face == nullptr &&
        FT_New_Memory_Face(library(), static_cast<const FT_Byte *>(src->FontData), src->FontDataSize,
                           static_cast<FT_Long>(src->FontNo), &source.face) == 0)
    {
        FT_Select_Charmap(source.face, FT_ENCODING_UNICODE);
    }
    return true;
}

/// The copy goes with its source: the atlas frees the bytes after this.
void srcDestroy(ImFontAtlas *atlas, ImFontConfig *src)
{
    if (const auto it = byCopy().find(src->FontLoaderData); it != byCopy().end())
    {
        if (it->second.face != nullptr)
        {
            FT_Done_Face(it->second.face);
        }
        byCopy().erase(it);
    }
    stock()->FontSrcDestroy(atlas, src);
}

/// A character the font lacks that should not show the missing-glyph mark:
/// a space of Unicode's named width, or a format character that draws
/// nothing. Its width in em, or < 0 for everything else. The corpus's
/// example sentences carry narrow no-break, thin and hair spaces and
/// direction marks (133 spaces alone), each drawn as the missing-glyph mark.
float synthesizedWidth(const AliasSource &source, ImWchar c)
{
    switch (c)
    {
    case 0x2000: // en quad
        return 0.5f;
    case 0x2001: // em quad
        return 1.0f;
    case 0x2004: // three-per-em space
        return 1.0f / 3.0f;
    case 0x2005: // four-per-em space
        return 0.25f;
    case 0x2006: // six-per-em space
        return 1.0f / 6.0f;
    case 0x2009: // thin space
    case 0x202F: // narrow no-break space
        return 0.2f;
    case 0x200A: // hair space
        return 0.1f;
    case 0x205F: // medium mathematical space
        return 4.0f / 18.0f;
    case 0x2007: // figure space: a digit's width
    case 0x2008: // punctuation space: a full stop's width
    {
        FT_Fixed advance = 0;
        const FT_UInt glyph = FT_Get_Char_Index(source.face, c == 0x2007 ? '0' : '.');
        if (glyph == 0 || FT_Get_Advance(source.face, glyph, FT_LOAD_NO_SCALE, &advance) != 0)
        {
            return 0.5f;
        }
        return static_cast<float>(advance) / static_cast<float>(source.face->units_per_EM);
    }
    case 0x200B:
    case 0x200C:
    case 0x200D:
    case 0x200E:
    case 0x200F: // zero width, joiners, direction marks
    case 0x2028:
    case 0x2029: // line and paragraph separators
    case 0x202A:
    case 0x202B:
    case 0x202C:
    case 0x202D:
    case 0x202E: // embeddings and overrides
    case 0x2060:
    case 0x2061:
    case 0x2062:
    case 0x2063:
    case 0x2064: // word joiner, invisible operators
    case 0x2066:
    case 0x2067:
    case 0x2068:
    case 0x2069: // isolates
    case 0xFE0E:
    case 0xFE0F: // variation selectors
    case 0xFEFF: // byte order mark
        return 0.0f;
    default:
        return -1.0f;
    }
}

/// Whether @p src is the last font of its chain: ImGui asks the merged
/// sources in order and takes the first answer, so only the last may
/// answer for a character none of them has.
bool lastOfChain(const ImFontConfig *src)
{
    return src->DstFont != nullptr && !src->DstFont->Sources.empty() && src->DstFont->Sources.back() == src;
}

/// A glyph index no font has: the character itself, above FreeType's range.
/// It stands for an ink-less character the font lacks.
constexpr int32_t kSynthesized = 0x40000000;

/// The glyph a character is drawn with: an alias's, the font's own, or - in
/// the last font of the chain only - a synthesized one for a space or a
/// format character. 0 when this font has none.
int glyphIndexOf(ImFontAtlas *atlas, ImFontConfig *src, ImWchar codepoint)
{
    const AliasSource *source = sourceOf(src);
    if (source != nullptr)
    {
        if (const int32_t glyph = aliasGlyph(*source, codepoint); glyph != 0)
        {
            return glyph;
        }
    }
    if (const int glyph = stock()->FontSrcGetGlyphIndexFromCodepoint(atlas, src, codepoint); glyph != 0)
    {
        return glyph;
    }
    if (source != nullptr && lastOfChain(src) && synthesizedWidth(*source, codepoint) >= 0.0f)
    {
        return kSynthesized | static_cast<int32_t>(codepoint);
    }
    return 0;
}

bool containsGlyph(ImFontAtlas *atlas, ImFontConfig *src, int glyphIndex)
{
    return (glyphIndex & kSynthesized) != 0 || stock()->FontSrcContainsGlyph(atlas, src, glyphIndex);
}

bool bakedLoadGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *loaderData, int glyphIndex,
                    ImFontGlyph *outGlyph, float *outAdvanceX)
{
    if ((glyphIndex & kSynthesized) == 0)
    {
        return stock()->FontBakedLoadGlyph(atlas, src, baked, loaderData, glyphIndex, outGlyph, outAdvanceX);
    }
    // A space of its named width, or nothing at all - never the missing-glyph
    // mark for a character that has no ink.
    const AliasSource *source = sourceOf(src);
    if (source == nullptr)
    {
        return false;
    }
    const float width = synthesizedWidth(*source, static_cast<ImWchar>(glyphIndex & ~kSynthesized));
    if (width < 0.0f)
    {
        return false;
    }
    const float line = static_cast<float>(source->face->ascender - source->face->descender);
    const float emPx = line > 0.0f ? baked->Size * static_cast<float>(source->face->units_per_EM) / line : baked->Size;
    if (outAdvanceX != nullptr)
    {
        *outAdvanceX = width * emPx;
        return true;
    }
    outGlyph->AdvanceX = width * emPx;
    outGlyph->Visible = false;
    return true;
}

const ImFontLoader *aliasLoader()
{
    static const ImFontLoader loader = []
    {
        ImFontLoader l = *stock();
        l.Name = "FreeType + glyph aliases (KaiwaLens)";
        l.LoaderInit = nullptr; // the atlas's own FreeType loader owns the library
        l.LoaderShutdown = nullptr;
        l.FontSrcInit = srcInit;
        l.FontSrcDestroy = srcDestroy;
        l.FontSrcGetGlyphIndexFromCodepoint = glyphIndexOf;
        l.FontSrcContainsGlyph = containsGlyph;
        l.FontBakedLoadGlyph = bakedLoadGlyph;
        return l;
    }();
    return &loader;
}

} // namespace

void useGlyphAliases(ImFontConfig &config, std::span<const uint8_t> fontBytes,
                     const std::vector<std::pair<uint32_t, uint16_t>> &aliases)
{
    RECORD_CALL();
    // By the font's identity, shared by every atlas that loads the same bytes.
    // An empty list adds the font without taking anything away: a window that
    // wants no aliases of its own (the tour's, the toast's) must not erase
    // those the main window registered. It did, 2026-09-29, and every column
    // drawn after the first toast lost the font's own vertical glyphs.
    auto &registered = aliasesByFont()[fontIdentity(fontBytes.data(), static_cast<int32_t>(fontBytes.size()))];
    if (!aliases.empty())
    {
        registered = aliases;
        std::sort(registered.begin(), registered.end());
    }
    config.FontLoader = aliasLoader();
}

} // namespace JText
