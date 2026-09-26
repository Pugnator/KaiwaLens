/**
 * @file glyph_alias_loader.cc
 * @brief The stock stb_truetype loader, plus glyphs reached by alias
 *        (spec 025, research R12).
 */

#include "glyph_alias_loader.hpp"

#include "metrics/profiler.hpp"

#include "imgui_internal.h"

// A private copy of stb_truetype, static like imgui_draw.cpp's: the stock
// loader keeps its font info in a struct of its own, so this one keeps its
// own too, and both read the same font bytes.
#include <cassert>
#include <cmath>
#include <cstdlib>
#include <cstring>
// stb_truetype's packing half wants stb_rect_pack, and imgui_internal.h has
// already named stbrp_node: include the packer first, as imgui_draw.cpp does,
// as a private static copy too (only the rasteriser is used).
#define STBRP_STATIC
#define STB_RECT_PACK_IMPLEMENTATION
#include "imstb_rectpack.h"
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_assert(x) ((void)0)
#include "imstb_truetype.h"

#include <algorithm>
#include <unordered_map>

namespace JText
{
namespace
{

/// One copy of a font's bytes in an atlas: its aliases (shared by every
/// copy of the same font) and its own stb view - the main window and the
/// popup host each hold a copy, and neither may read the other's.
struct AliasSource
{
    const std::vector<std::pair<uint32_t, uint16_t>> *aliases = nullptr; ///< sorted by codepoint
    stbtt_fontinfo info{};
    float scaleFactor = 0.0f; ///< stbtt_ScaleForPixelHeight(1), as the stock loader's
    bool ready = false;
};

/// Which font: its size and a hash of its table directory (every table's
/// tag, checksum, offset and length). Not the bytes' address - AddFont
/// copies bytes it does not own (imgui_draw.cpp, ImMemdup), so the pointer
/// the caller had never reaches the loader - and not the config's, which
/// moves as the atlas's source vector grows.
uint64_t fontIdentity(const void *data, int size)
{
    const auto *bytes = static_cast<const unsigned char *>(data);
    const int tables = size >= 6 ? (bytes[4] << 8) | bytes[5] : 0;
    const int directory = std::min(size, 12 + 16 * tables);
    uint64_t hash = 1469598103934665603ull ^ static_cast<uint64_t>(size);
    for (int i = 0; i < directory; ++i)
    {
        hash = (hash ^ bytes[i]) * 1099511628211ull;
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
/// the hash once per copy. A font without aliases maps to an empty source.
std::unordered_map<const void *, AliasSource> &byCopy()
{
    static std::unordered_map<const void *, AliasSource> map;
    return map;
}

const ImFontLoader *stock()
{
    return ImFontAtlasGetFontLoaderForStbTruetype();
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
    return it->second.aliases != nullptr ? &it->second : nullptr;
}

/// The glyph an alias stands for, 0 when @p codepoint is no alias.
int aliasGlyph(const AliasSource &source, ImWchar codepoint)
{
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
    if (AliasSource *source = sourceOf(src); source != nullptr && !source->ready)
    {
        auto *data = static_cast<unsigned char *>(src->FontData);
        const int offset = stbtt_GetFontOffsetForIndex(data, src->FontNo);
        if (offset >= 0 && stbtt_InitFont(&source->info, data, offset))
        {
            source->scaleFactor = stbtt_ScaleForPixelHeight(&source->info, 1.0f);
            source->ready = true;
        }
    }
    return true;
}

/// The copy goes with its source: the atlas frees the bytes after this.
void srcDestroy(ImFontAtlas *atlas, ImFontConfig *src)
{
    byCopy().erase(src->FontData);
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
        int advance = 0;
        int lsb = 0;
        stbtt_GetCodepointHMetrics(&source.info, c == 0x2007 ? '0' : '.', &advance, &lsb);
        return static_cast<float>(advance) * stbtt_ScaleForMappingEmToPixels(&source.info, 1.0f);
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

bool containsGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImWchar codepoint)
{
    const AliasSource *source = sourceOf(src);
    if (source != nullptr && source->ready && aliasGlyph(*source, codepoint))
    {
        return true;
    }
    if (stock()->FontSrcContainsGlyph(atlas, src, codepoint))
    {
        return true;
    }
    return source != nullptr && source->ready && synthesizedWidth(*source, codepoint) >= 0.0f;
}

/// An aliased glyph, rasterised the way the stock loader rasterises one
/// (imgui_draw.cpp, ImGui_ImplStbTrueType_FontBakedLoadGlyph): same scales,
/// same oversampling, same offsets - only the glyph index comes from the
/// alias instead of the cmap.
bool loadAliasGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, const AliasSource &source,
                    int glyphIndex, ImWchar codepoint, ImFontGlyph *outGlyph, float *outAdvanceX)
{
    int oversampleH = 1;
    int oversampleV = 1;
    ImFontAtlasBuildGetOversampleFactors(src, baked, &oversampleH, &oversampleV);
    const float scaleForLayout = source.scaleFactor * baked->Size;
    const float density = src->RasterizerDensity * baked->RasterizerDensity;
    const float scaleX = source.scaleFactor * baked->Size * density * static_cast<float>(oversampleH);
    const float scaleY = source.scaleFactor * baked->Size * density * static_cast<float>(oversampleV);

    int x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    int advance = 0, lsb = 0;
    stbtt_GetGlyphBitmapBoxSubpixel(&source.info, glyphIndex, scaleX, scaleY, 0, 0, &x0, &y0, &x1, &y1);
    stbtt_GetGlyphHMetrics(&source.info, glyphIndex, &advance, &lsb);
    if (outAdvanceX != nullptr)
    {
        *outAdvanceX = static_cast<float>(advance) * scaleForLayout;
        return true;
    }
    outGlyph->Codepoint = codepoint;
    outGlyph->AdvanceX = static_cast<float>(advance) * scaleForLayout;
    if (x0 == x1 || y0 == y1)
    {
        return true; // no ink
    }
    const int w = x1 - x0 + oversampleH - 1;
    const int h = y1 - y0 + oversampleV - 1;
    const ImFontAtlasRectId pack = ImFontAtlasPackAddRect(atlas, w, h);
    if (pack == ImFontAtlasRectId_Invalid)
    {
        return false;
    }
    ImTextureRect *r = ImFontAtlasPackGetRect(atlas, pack);
    stbtt_GetGlyphBitmapBox(&source.info, glyphIndex, scaleX, scaleY, &x0, &y0, &x1, &y1);
    ImVector<unsigned char> &pixels = atlas->Builder->TempBuffer;
    pixels.resize(w * h);
    std::memset(pixels.Data, 0, static_cast<std::size_t>(w * h));
    float subX = 0.0f;
    float subY = 0.0f;
    stbtt_MakeGlyphBitmapSubpixelPrefilter(&source.info, pixels.Data, w, h, w, scaleX, scaleY, 0, 0, oversampleH,
                                           oversampleV, &subX, &subY, glyphIndex);

    const float refSize = baked->ContainerFont->Sources[0]->SizePixels;
    const float offsetsScale = refSize != 0.0f ? baked->Size / refSize : 1.0f;
    float offX = src->GlyphOffset.x * offsetsScale;
    float offY = src->GlyphOffset.y * offsetsScale;
    if (src->PixelSnapH)
    {
        offX = IM_ROUND(offX);
    }
    if (src->PixelSnapV)
    {
        offY = IM_ROUND(offY);
    }
    offX += subX;
    offY += subY + IM_ROUND(baked->Ascent);
    const float recipH = 1.0f / (static_cast<float>(oversampleH) * density);
    const float recipV = 1.0f / (static_cast<float>(oversampleV) * density);
    outGlyph->X0 = static_cast<float>(x0) * recipH + offX;
    outGlyph->Y0 = static_cast<float>(y0) * recipV + offY;
    outGlyph->X1 = static_cast<float>(x0 + static_cast<int>(r->w)) * recipH + offX;
    outGlyph->Y1 = static_cast<float>(y0 + static_cast<int>(r->h)) * recipV + offY;
    outGlyph->Visible = true;
    outGlyph->PackId = pack;
    ImFontAtlasBakedSetFontGlyphBitmap(atlas, baked, src, outGlyph, r, pixels.Data, ImTextureFormat_Alpha8, w);
    return true;
}

bool bakedLoadGlyph(ImFontAtlas *atlas, ImFontConfig *src, ImFontBaked *baked, void *loaderData, ImWchar codepoint,
                    ImFontGlyph *outGlyph, float *outAdvanceX)
{
    const AliasSource *source = sourceOf(src);
    if (source != nullptr && source->ready)
    {
        if (const int glyph = aliasGlyph(*source, codepoint); glyph != 0)
        {
            return loadAliasGlyph(atlas, src, baked, *source, glyph, codepoint, outGlyph, outAdvanceX);
        }
    }
    if (stock()->FontBakedLoadGlyph(atlas, src, baked, loaderData, codepoint, outGlyph, outAdvanceX))
    {
        return true;
    }
    // Not in the font: a space of its named width, or nothing at all -
    // never the missing-glyph mark for a character that has no ink.
    const float width = source != nullptr && source->ready ? synthesizedWidth(*source, codepoint) : -1.0f;
    if (width < 0.0f)
    {
        return false;
    }
    const float emPx = baked->Size * source->scaleFactor / stbtt_ScaleForMappingEmToPixels(&source->info, 1.0f);
    if (outAdvanceX != nullptr)
    {
        *outAdvanceX = width * emPx;
        return true;
    }
    outGlyph->Codepoint = codepoint;
    outGlyph->AdvanceX = width * emPx;
    outGlyph->Visible = false;
    return true;
}

const ImFontLoader *aliasLoader()
{
    static const ImFontLoader loader = []
    {
        ImFontLoader l = *stock();
        l.Name = "stb_truetype + glyph aliases (KaiwaLens)";
        l.FontSrcInit = srcInit;
        l.FontSrcDestroy = srcDestroy;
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
    auto &registered = aliasesByFont()[fontIdentity(fontBytes.data(), static_cast<int>(fontBytes.size()))];
    registered = aliases;
    std::sort(registered.begin(), registered.end());
    config.FontLoader = aliasLoader();
}

} // namespace JText
