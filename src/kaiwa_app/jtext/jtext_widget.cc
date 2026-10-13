/**
 * @file jtext_widget.cc
 * @brief Draws a JText layout through ImDrawList and makes every word an
 *        item (spec 025, T010 horizontal, T034/T047 vertical).
 */

#include "jtext_widget.hh"

#include "glyph_alias_loader.hh"
#include "kaiwa_theme.hh"
#include "metrics/profiler.hh"
#include "vertical_font.hh"

#include "imgui_internal.h"

#include <cstdint>
#include <algorithm>
#include <cfloat>
#include <optional>
#include <string>

namespace JText
{
namespace
{

/// The font's vertical tables, read once at font load (installVerticalFont).
/// The app has one font; the popup host and the UI host load the same bytes.
std::optional<VerticalFont> g_verticalFont;
std::size_t g_verticalFontBytes = 0;

ImU32 colourOf(ColourRole role)
{
    const KaiwaPalette &p = kaiwaTheme();
    switch (role)
    {
    case ColourRole::InkSoft:
        // Ink follows the window's own text colour, not the palette: the
        // words sit beside text drawn by ImGui, and the UI host's style and
        // palette disagree - the first capture had every Ink word dark on
        // a dark card (spec 025 T014, 2026-09-25).
        return ImGui::GetColorU32(ImGuiCol_TextDisabled);
    case ColourRole::WordNew:
        return ImGui::GetColorU32(p.wordNew);
    case ColourRole::WordLearning:
        return ImGui::GetColorU32(p.wordLearning);
    case ColourRole::WordKnown:
        return ImGui::GetColorU32(p.wordKnown);
    case ColourRole::ExampleWord0:
    case ColourRole::ExampleWord1:
    case ColourRole::ExampleWord2:
    case ColourRole::ExampleWord3:
    case ColourRole::ExampleWord4:
        return ImGui::GetColorU32(
            p.exampleWord[static_cast<int32_t>(role) - static_cast<int32_t>(ColourRole::ExampleWord0)]);
    case ColourRole::PopupWord0:
    case ColourRole::PopupWord1:
    case ColourRole::PopupWord2:
    case ColourRole::PopupWord3:
    case ColourRole::PopupWord4:
        return ImGui::GetColorU32(
            p.popupWord[static_cast<int32_t>(role) - static_cast<int32_t>(ColourRole::PopupWord0)]);
    case ColourRole::Accent:
        return ImGui::GetColorU32(p.accentText);
    case ColourRole::Ink:
    default:
        return ImGui::GetColorU32(ImGuiCol_Text);
    }
}

/// The same colour at about half its strength, for text that is not final.
ImU32 fainter(ImU32 colour)
{
    const ImU32 alpha = (colour >> IM_COL32_A_SHIFT) & 0xff;
    return (colour & ~(0xffu << IM_COL32_A_SHIFT)) | ((alpha * 55 / 100) << IM_COL32_A_SHIFT);
}

ImVec2 add(const ImVec2 &a, const Vec2 &b)
{
    return ImVec2(a.x + b.x, a.y + b.y);
}

/// One glyph of a column as a textured quad (research R12). Upright: its
/// top the font's vmtx top bearing below the cell's top, centred across the
/// column. Turned: a quarter turn clockwise, the pen at the cell's top, the
/// em box's centre line on the column's centre - as a browser sets
/// sideways text on the central baseline.
void drawGlyph(ImDrawList *draw, ImFont *font, ImFontBaked *baked, float size, const Cell &cell, const ImVec2 &origin,
               ImU32 colour)
{
    const ImFontGlyph *glyph = baked->FindGlyph(static_cast<ImWchar>(cell.codepoint));
    if (glyph == nullptr || !glyph->Visible)
    {
        return;
    }
    // The atlas bakes at a rounded size and RenderText scales each glyph by
    // size / baked->Size; so must this, or a column fitted at 13.5 px draws
    // its glyphs at the baked size instead.
    const float scale = size / baked->Size;
    const float x0 = glyph->X0 * scale;
    const float y0 = glyph->Y0 * scale; // the ink's top, from the LINE's top
    const float x1 = glyph->X1 * scale;
    const float y1 = glyph->Y1 * scale;
    const ImVec2 cellAt = add(origin, cell.pos);
    const auto quad = [&](ImVec2 a, ImVec2 b, ImVec2 c, ImVec2 d)
    {
        draw->AddImageQuad(font->ContainerAtlas->TexRef, a, b, c, d, ImVec2(glyph->U0, glyph->V0),
                           ImVec2(glyph->U1, glyph->V0), ImVec2(glyph->U1, glyph->V1), ImVec2(glyph->U0, glyph->V1),
                           colour);
    };
    if (!cell.rotate)
    {
        ImVec2 at = cellAt;
        // Across: centred, so a glyph narrower than the em (a digit, a Latin
        // letter) stands in the middle, not on the column's left edge.
        at.x += (cell.size.x - glyph->AdvanceX * scale) * 0.5f;
        // Down: the ink's top at the font's top bearing. Without vmtx, the
        // line's box centred on the cell.
        at.y += cell.inkTop >= 0.0f ? cell.inkTop - y0 : (cell.size.y - size) * 0.5f;
        quad(ImVec2(at.x + x0, at.y + y0), ImVec2(at.x + x1, at.y + y0), ImVec2(at.x + x1, at.y + y1),
             ImVec2(at.x + x0, at.y + y1));
        return;
    }
    // Turned clockwise (y down): the glyph's x runs down the column from the
    // cell's top; its y, measured from the em box's centre line, runs right
    // to left across the column.
    const float centreLine = (g_verticalFont ? g_verticalFont->emCentreOfSize() : 0.5f) * size;
    const float columnCentre = cellAt.x + cell.size.x * 0.5f;
    const auto turn = [&](float gx, float gy) { return ImVec2(columnCentre - (gy - centreLine), cellAt.y + gx); };
    quad(turn(x0, y0), turn(x1, y0), turn(x1, y1), turn(x0, y1));
}

} // namespace

Measure measureWithCurrentFont()
{
    Measure m;
    ImFont *font = ImGui::GetFont();
    // Measured as drawn: through the font's Japanese forms (draw() writes
    // rows through them too), or the full-width bar would be laid out at
    // the em dash's width.
    m.width = [font](std::string_view text, float size)
    {
        if (g_verticalFont)
        {
            const std::string shown = g_verticalFont->japaneseForms(text);
            return font->CalcTextSizeA(size, FLT_MAX, 0.0f, shown.data(), shown.data() + shown.size()).x;
        }
        return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x;
    };
    m.lineHeight = 1.0f; // ImGui: a line is as tall as the font size
    // The em: a full-width glyph's advance at the current size, over that
    // size (0.69 for the bundled font, whose line is 1.448 em).
    const float probe = ImGui::GetFontSize();
    const char *ji = "\xE5\xAD\x97"; // 字
    const float advance = probe > 0.0f ? font->CalcTextSizeA(probe, FLT_MAX, 0.0f, ji, ji + 3).x : 0.0f;
    m.em = advance > 0.0f ? advance / probe : 1.0f;
    if (g_verticalFont)
    {
        // The font's own answer for columns: its vertical glyphs, vmtx and
        // Unicode's orientation (research R12).
        m.em = g_verticalFont->emOfSize();
        m.vertical = [](uint32_t codepoint) { return g_verticalFont->glyph(codepoint); };
    }
    return m;
}

void installVerticalFont(ImFontConfig &config, std::span<const uint8_t> bytes)
{
    RECORD_CALL();
    if (!g_verticalFont || g_verticalFontBytes != bytes.size())
    {
        g_verticalFont = VerticalFont::read(bytes);
        g_verticalFontBytes = bytes.size();
    }
    if (g_verticalFont)
    {
        // Per copy of the bytes: the popup host loads its own.
        useGlyphAliases(config, bytes, g_verticalFont->aliases());
    }
}

const VerticalFont *installedVerticalFont()
{
    return g_verticalFont ? &*g_verticalFont : nullptr;
}

Interaction draw(const char *id, const Layout &layout, const std::vector<Token> &tokens, std::optional<ImVec2> origin)
{
    RECORD_CALL();
    Interaction out;
    ImGuiWindow *window = ImGui::GetCurrentWindow();
    if (window->SkipItems || layout.cells.empty())
    {
        return out;
    }
    const ImVec2 at = origin.value_or(ImGui::GetCursorScreenPos());
    if (!origin)
    {
        // Reserve the space at the cursor; the words are items of their own.
        ImGui::Dummy(ImVec2(layout.size.x, layout.size.y));
    }

    ImGui::PushID(id);
    ImGuiContext &g = *ImGui::GetCurrentContext(); // the item-info hook macro reads it
    ImDrawList *draw = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const KaiwaPalette &palette = kaiwaTheme();
    const bool vertical = layout.direction == Direction::Vertical;

    // ── 1. Items: one per word rectangle, stable by index ───────────────
    int32_t lastToken = -1;
    for (const WordRect &rect : layout.words)
    {
        const bool actionable = rect.token >= 0 && rect.token < static_cast<int32_t>(tokens.size()) &&
                                tokens[static_cast<std::size_t>(rect.token)].actionable;
        std::string label = "###w" + std::to_string(rect.token);
        if (rect.token == lastToken)
        {
            label += 'b';
        }
        lastToken = rect.token;
        const ImGuiID itemId = window->GetID(label.c_str());
        const ImRect bb(add(at, rect.min), add(at, rect.max));
        ImGui::ItemAdd(bb, itemId);
        // The test engine matches a path like **/###w2 by LABEL, which only
        // items that report one carry; ItemAdd alone registers the ID.
        IMGUI_TEST_ENGINE_ITEM_INFO(itemId, label.c_str(), g.LastItemData.StatusFlags);
        out.screenRects.push_back({rect.token, bb.Min, bb.Max});
        if (!actionable)
        {
            continue;
        }
        if (ImGui::ItemHoverable(bb, itemId, g.LastItemData.ItemFlags))
        {
            out.hovered = rect.token;
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            if (ImGui::IsMouseClicked(ImGuiMouseButton_Left))
            {
                out.clicked = rect.token;
            }
        }
    }

    // ── 2. Backgrounds: the pinned word, then the hovered one ───────────
    const ImU32 pinnedBack = ImGui::GetColorU32(ImVec4(palette.accent.x, palette.accent.y, palette.accent.z, 0.35f));
    const ImU32 hoverBack = ImGui::GetColorU32(ImVec4(palette.accent.x, palette.accent.y, palette.accent.z, 0.18f));
    for (const WordRect &rect : layout.words)
    {
        if (rect.token < 0 || rect.token >= static_cast<int32_t>(tokens.size()))
        {
            continue;
        }
        const Token &token = tokens[static_cast<std::size_t>(rect.token)];
        if (token.pinned)
        {
            draw->AddRectFilled(add(at, rect.min), add(at, rect.max), pinnedBack, 2.0f);
        }
        else if (rect.token == out.hovered)
        {
            draw->AddRectFilled(add(at, rect.min), add(at, rect.max), hoverBack, 2.0f);
        }
    }

    // ── 3. Underlines: one line under each run of words sharing a span ──
    const ImU32 underline = ImGui::GetColorU32(palette.accentText);
    for (std::size_t i = 0; i < layout.words.size();)
    {
        const WordRect &first = layout.words[i];
        const int32_t span = first.token >= 0 && first.token < static_cast<int32_t>(tokens.size())
                                 ? tokens[static_cast<std::size_t>(first.token)].span
                                 : -1;
        std::size_t j = i + 1;
        while (span >= 0 && j < layout.words.size() && layout.words[j].line == first.line &&
               layout.words[j].token < static_cast<int32_t>(tokens.size()) &&
               tokens[static_cast<std::size_t>(layout.words[j].token)].span == span)
        {
            ++j;
        }
        if (span >= 0)
        {
            const WordRect &last = layout.words[j - 1];
            if (vertical)
            {
                // A column: the line runs down its left edge.
                draw->AddLine(ImVec2(at.x + first.min.x + 1.0f, at.y + first.min.y),
                              ImVec2(at.x + first.min.x + 1.0f, at.y + last.max.y), underline, 1.5f);
            }
            else
            {
                draw->AddLine(ImVec2(at.x + first.min.x, at.y + first.max.y - 1.0f),
                              ImVec2(at.x + last.max.x, at.y + first.max.y - 1.0f), underline, 1.5f);
            }
        }
        i = j;
    }

    // ── 3b. Each word's own mark: solid or dotted, in soft ink ──────────
    const ImU32 markColour = colourOf(ColourRole::InkSoft);
    for (const WordRect &rect : layout.words)
    {
        if (rect.token < 0 || rect.token >= static_cast<int32_t>(tokens.size()))
        {
            continue;
        }
        const WordMark mark = tokens[static_cast<std::size_t>(rect.token)].mark;
        if (mark == WordMark::None)
        {
            continue;
        }
        // A row: under the word; a column: down its left edge.
        const ImVec2 from = vertical ? ImVec2(at.x + rect.min.x + 1.0f, at.y + rect.min.y)
                                     : ImVec2(at.x + rect.min.x, at.y + rect.max.y - 1.0f);
        const ImVec2 to = vertical ? ImVec2(at.x + rect.min.x + 1.0f, at.y + rect.max.y)
                                   : ImVec2(at.x + rect.max.x, at.y + rect.max.y - 1.0f);
        if (mark == WordMark::Solid)
        {
            draw->AddLine(from, to, markColour, 1.5f);
            continue;
        }
        constexpr float kDot = 2.0f; // [H] a dot and the gap after it, in pixels
        const float length = vertical ? to.y - from.y : to.x - from.x;
        for (float d = 0.0f; d < length; d += kDot * 2.0f)
        {
            const float e = std::min(d + kDot, length);
            draw->AddLine(vertical ? ImVec2(from.x, from.y + d) : ImVec2(from.x + d, from.y),
                          vertical ? ImVec2(from.x, from.y + e) : ImVec2(from.x + e, from.y), markColour, 1.5f);
        }
    }

    // ── 4. The glyphs ───────────────────────────────────────────────────
    ImFontBaked *baked = font->GetFontBaked(layout.fontSize);
    for (std::size_t i = 0; i < layout.cells.size();)
    {
        const Cell &first = layout.cells[i];
        const Token *token = first.token >= 0 && first.token < static_cast<int32_t>(tokens.size())
                                 ? &tokens[static_cast<std::size_t>(first.token)]
                                 : nullptr;
        ImU32 colour = colourOf(token ? token->role : ColourRole::Ink);
        if (token && token->dim)
        {
            colour = fainter(colour);
        }
        if (!vertical)
        {
            // A horizontal run: every following cell of the same word on the
            // same line, drawn as one text call so the renderer shapes it.
            std::size_t j = i + 1;
            while (j < layout.cells.size() && layout.cells[j].token == first.token &&
                   layout.cells[j].line == first.line && layout.cells[j].form == VerticalForm::None &&
                   layout.cells[j].byteBegin == layout.cells[j - 1].byteEnd)
            {
                ++j;
            }
            if (token)
            {
                const std::string_view run(token->text.data() + first.byteBegin,
                                           static_cast<std::size_t>(layout.cells[j - 1].byteEnd - first.byteBegin));
                // The font's Japanese forms, as a browser sets lang="ja".
                const std::string shown = g_verticalFont ? g_verticalFont->japaneseForms(run) : std::string(run);
                draw->AddText(font, layout.fontSize, add(at, first.pos), colour, shown.data(),
                              shown.data() + shown.size());
            }
            i = j;
            continue;
        }
        drawGlyph(draw, font, baked, layout.fontSize, first, at, colour);
        ++i;
    }

    // ── 5. Ruby ─────────────────────────────────────────────────────────
    const ImU32 plainRubyColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const float rubySize = layout.fontSize * layout.rubyScale;
    for (const RubyRun &run : layout.ruby)
    {
        const bool dimRun = run.token >= 0 && run.token < static_cast<int32_t>(tokens.size()) &&
                            tokens[static_cast<std::size_t>(run.token)].dim;
        const ImU32 rubyColour = dimRun ? fainter(plainRubyColour) : plainRubyColour;
        for (std::size_t s = 0; s < run.segments.size() && s < run.positions.size(); ++s)
        {
            const std::string &reading = run.segments[s].furigana;
            if (reading.empty())
            {
                continue;
            }
            if (!vertical)
            {
                draw->AddText(font, rubySize, add(at, run.positions[s]), rubyColour, reading.c_str());
                continue;
            }
            // Beside a column the reading runs down it too, a kana per step
            // of its own advance - the extent the layout reserved for it.
            ImVec2 pen = add(at, run.positions[s]);
            for (std::size_t b = 0; b < reading.size();)
            {
                const auto lead = static_cast<uint8_t>(reading[b]);
                const std::size_t length = lead >= 0xF0 ? 4 : lead >= 0xE0 ? 3 : lead >= 0xC0 ? 2 : 1;
                const char *begin = reading.data() + b;
                const char *end = begin + (std::min)(length, reading.size() - b);
                draw->AddText(font, rubySize, pen, rubyColour, begin, end);
                pen.y += font->CalcTextSizeA(rubySize, FLT_MAX, 0.0f, begin, end).x;
                b += length;
            }
        }
    }

    ImGui::PopID();
    return out;
}

} // namespace JText
