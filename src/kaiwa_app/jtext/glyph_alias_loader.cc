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
#include FT_SIZES_H
#include FT_SYNTHESIS_H

#include <algorithm>
#include <cstring>
#include <unordered_map>

namespace JText
{
namespace
{

/// One copy of a font's bytes in an atlas: its aliases (shared by every
/// copy of the same font) and a FreeType face of its own - the stock
/// loader's face is private to it, and the main window and the popup host
/// each hold a copy of the bytes. Sizes are per baked size, requested as the
/// stock loader requests them.
struct AliasSource
{
    const std::vector<std::pair<uint32_t, uint16_t>> *aliases = nullptr; ///< sorted by codepoint
    FT_Face face = nullptr;
    FT_Int32 loadFlags = 0;
    uint32_t userFlags = 0;
    std::unordered_map<const ImFontBaked *, FT_Size> sizes;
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

/// The atlas's copy of the bytes -> its source: the lookup is per glyph,
/// the hash once per copy.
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
    auto it = byCopy().find(src->FontData);
    if (it == byCopy().end())
    {
        AliasSource source;
        const auto aliases = aliasesByFont().find(fontIdentity(src->FontData, src->FontDataSize));
        source.aliases = aliases == aliasesByFont().end() ? nullptr : &aliases->second;
        it = byCopy().emplace(src->FontData, source).first;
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

/// The stock loader's load flags for these user flags
/// (imgui_freetype.cpp, ImGui_ImplFreeType_FontSrcData::InitFont).
FT_Int32 loadFlagsFor(uint32_t user)
{
    FT_Int32 flags = 0;
    if ((user & ImGuiFreeTypeLoaderFlags_Bitmap) == 0)
    {
        flags |= FT_LOAD_NO_BITMAP;
    }
    if (user & ImGuiFreeTypeLoaderFlags_NoHinting)
    {
        flags |= FT_LOAD_NO_HINTING;
    }
    if (user & ImGuiFreeTypeLoaderFlags_NoAutoHint)
    {
        flags |= FT_LOAD_NO_AUTOHINT;
    }
    if (user & ImGuiFreeTypeLoaderFlags_ForceAutoHint)
    {
        flags |= FT_LOAD_FORCE_AUTOHINT;
    }
    if (user & ImGuiFreeTypeLoaderFlags_LightHinting)
    {
        flags |= FT_LOAD_TARGET_LIGHT;
    }
    else if (user & ImGuiFreeTypeLoaderFlags_MonoHinting)
    {
        flags |= FT_LOAD_TARGET_MONO;
    }
    else
    {
        flags |= FT_LOAD_TARGET_NORMAL; //-V616
    }
    return flags;
}

bool srcInit(ImFontAtlas *atlas, ImFontConfig *src)
{
    if (!stock()->FontSrcInit(atlas, src))
    {
        return false;
    }
    auto it = byCopy().find(src->FontData);
    if (it == byCopy().end())
    {
        sourceOf(src);
        it = byCopy().find(src->FontData);
    }
    AliasSource &source = it->second;
    if (source.face == nullptr &&
        FT_New_Memory_Face(library(), static_cast<const FT_Byte *>(src->FontData), src->FontDataSize,
                           static_cast<FT_Long>(src->FontNo), &source.face) == 0)
    {
        FT_Select_Charmap(source.face, FT_ENCODING_UNICODE);
        source.userFlags = src->FontLoaderFlags | atlas->FontLoaderFlags;
        source.loadFlags = loadFlagsFor(source.userFlags);
    }
    return true;
}

/// The copy goes with its source: the atlas frees the bytes after this.
void srcDestroy(ImFontAtlas *atlas, ImFontConfig *src)
{
    if (const auto it = byCopy().find(src->FontData); it != byCopy().end())
    {
        for (auto &[baked, size] : it->second.sizes)
        {
            FT_Done_Size(size);
        }
        if (it->second.face != nullptr)
        {
            FT_Done_Face(it->second.face);
        }
        byCopy().erase(it);
    }
    stock()->FontSrcDestroy(atlas, src);
}

void bakedDestroy(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *loaderData)
{
    if (AliasSource *source = sourceOf(src); source != nullptr)
    {
        if (const auto it = source->sizes.find(baked); it != source->sizes.end())
        {
            FT_Done_Size(it->second);
            source->sizes.erase(it);
        }
    }
    stock()->FontBakedDestroy(atlas, src, baked, loaderData);
}

/// Our face at @p baked's size, requested exactly as the stock loader
/// requests it (FontBakedInit: REAL_DIM, the line's height at the size).
bool activateSize(AliasSource &source, const ImFontConfig *src, ImFontBaked *baked)
{
    auto it = source.sizes.find(baked);
    if (it == source.sizes.end())
    {
        FT_Size size = nullptr;
        if (FT_New_Size(source.face, &size) != 0)
        {
            return false;
        }
        FT_Activate_Size(size);
        float pixels = baked->Size;
        if (src->MergeMode && src->SizePixels != 0.0f) //-V550
        {
            pixels *= src->SizePixels / baked->ContainerFont->Sources[0]->SizePixels;
        }
        const float density = src->RasterizerDensity * baked->RasterizerDensity;
        FT_Size_RequestRec req{};
        req.type = (source.userFlags & ImGuiFreeTypeLoaderFlags_Bitmap) ? FT_SIZE_REQUEST_TYPE_NOMINAL
                                                                        : FT_SIZE_REQUEST_TYPE_REAL_DIM;
        req.height = static_cast<FT_Long>(pixels * 64.0f * density);
        FT_Request_Size(source.face, &req);
        it = source.sizes.emplace(baked, size).first;
    }
    return FT_Activate_Size(it->second) == 0;
}

/// An aliased glyph, rasterised the way the stock loader rasterises one
/// (imgui_freetype.cpp, ImGui_ImplFreeType_FontBakedLoadGlyph): same size,
/// same hinting, same offsets - only the glyph index comes from the alias.
bool loadAliasGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, AliasSource &source, int32_t glyphIndex,
                    ImWchar codepoint, ImFontGlyph *outGlyph, float *outAdvanceX)
{
    if (!activateSize(source, src, baked) ||
        FT_Load_Glyph(source.face, static_cast<FT_UInt>(glyphIndex), source.loadFlags) != 0)
    {
        return false;
    }
    FT_GlyphSlot slot = source.face->glyph;
    if (source.userFlags & ImGuiFreeTypeLoaderFlags_Bold)
    {
        FT_GlyphSlot_Embolden(slot);
    }
    if (source.userFlags & ImGuiFreeTypeLoaderFlags_Oblique)
    {
        FT_GlyphSlot_Oblique(slot);
    }
    const float density = src->RasterizerDensity * baked->RasterizerDensity;
    const float advance = (static_cast<float>(slot->advance.x) / 64.0f) / density;
    if (outAdvanceX != nullptr)
    {
        *outAdvanceX = advance;
        return true;
    }
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0)
    {
        return false;
    }
    const FT_Bitmap &bitmap = slot->bitmap;
    const int32_t w = static_cast<int32_t>(bitmap.width);
    const int32_t h = static_cast<int32_t>(bitmap.rows);
    outGlyph->Codepoint = codepoint & 0x3FFFFFFU; // a 26-bit field; Unicode needs 21
    outGlyph->AdvanceX = advance;
    if (w == 0 || h == 0 || bitmap.pixel_mode != FT_PIXEL_MODE_GRAY)
    {
        return true; // no ink (or a format the stock loader converts and we never meet)
    }
    const ImFontAtlasRectId pack = ImFontAtlasPackAddRect(atlas, w, h);
    if (pack == ImFontAtlasRectId_Invalid)
    {
        return false;
    }
    ImTextureRect *r = ImFontAtlasPackGetRect(atlas, pack);
    ImVector<uint8_t> &pixels = atlas->Builder->TempBuffer;
    pixels.resize(w * h);
    for (int32_t y = 0; y < h; ++y)
    {
        std::memcpy(pixels.Data + static_cast<std::ptrdiff_t>(y) * w,
                    bitmap.buffer + static_cast<std::ptrdiff_t>(y) * bitmap.pitch, static_cast<std::size_t>(w));
    }
    const float refSize = baked->ContainerFont->Sources[0]->SizePixels;
    const float offsetsScale = refSize != 0.0f ? baked->Size / refSize : 1.0f; //-V550
    float offX = src->GlyphOffset.x * offsetsScale;
    float offY = src->GlyphOffset.y * offsetsScale + baked->Ascent;
    // IM_ROUND, not lround: the stock loader snaps with it, and an aliased
    // glyph must land where a stock one would, negative offsets included.
    if (src->PixelSnapH)
    {
        offX = IM_ROUND(offX); // NOLINT(bugprone-incorrect-roundings)
    }
    if (src->PixelSnapV)
    {
        offY = IM_ROUND(offY); // NOLINT(bugprone-incorrect-roundings)
    }
    const float recip = 1.0f / density;
    const float glyphX = static_cast<float>(slot->bitmap_left);
    const float glyphY = static_cast<float>(-slot->bitmap_top);
    outGlyph->X0 = glyphX * recip + offX;
    outGlyph->Y0 = glyphY * recip + offY;
    outGlyph->X1 = (glyphX + static_cast<float>(w)) * recip + offX;
    outGlyph->Y1 = (glyphY + static_cast<float>(h)) * recip + offY;
    outGlyph->Visible = true;
    outGlyph->PackId = pack;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, outGlyph, r, pixels.Data, ImTextureFormat_Alpha8, w);
    return true;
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

bool containsGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImWchar codepoint)
{
    const AliasSource *source = sourceOf(src);
    if (source != nullptr && aliasGlyph(*source, codepoint))
    {
        return true;
    }
    if (stock()->FontSrcContainsGlyph(atlas, src, codepoint))
    {
        return true;
    }
    return source != nullptr && lastOfChain(src) && synthesizedWidth(*source, codepoint) >= 0.0f;
}

bool bakedLoadGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *loaderData, ImWchar codepoint,
                    ImFontGlyph *outGlyph, float *outAdvanceX)
{
    AliasSource *source = sourceOf(src);
    if (source != nullptr)
    {
        if (const int32_t glyph = aliasGlyph(*source, codepoint); glyph != 0)
        {
            return loadAliasGlyph(atlas, src, baked, *source, glyph, codepoint, outGlyph, outAdvanceX);
        }
    }
    if (stock()->FontBakedLoadGlyph(atlas, src, baked, loaderData, codepoint, outGlyph, outAdvanceX))
    {
        return true;
    }
    // In no font of the chain: a space of its named width, or nothing at
    // all - never the missing-glyph mark for a character that has no ink.
    // Only the last font answers, so every font before it has had its turn.
    if (source == nullptr || !lastOfChain(src))
    {
        return false;
    }
    const float width = synthesizedWidth(*source, codepoint);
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
    outGlyph->Codepoint = codepoint & 0x3FFFFFFU; // a 26-bit field; Unicode needs 21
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
        l.FontSrcContainsGlyph = containsGlyph;
        l.FontBakedDestroy = bakedDestroy;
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
