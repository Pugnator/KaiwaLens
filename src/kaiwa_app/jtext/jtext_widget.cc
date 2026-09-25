/**
 * @file jtext_widget.cc
 * @brief Draws a JText layout through ImDrawList and makes every word an
 *        item (spec 025, T010 horizontal, T034 vertical).
 */

#include "jtext_widget.hpp"

#include "kaiwa_theme.hpp"
#include "metrics/profiler.hpp"

#include "imgui_internal.h"

#include <cfloat>
#include <string>

namespace JText
{
namespace
{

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
        return ImGui::GetColorU32(p.exampleWord[static_cast<int>(role) - static_cast<int>(ColourRole::ExampleWord0)]);
    case ColourRole::PopupWord0:
    case ColourRole::PopupWord1:
    case ColourRole::PopupWord2:
    case ColourRole::PopupWord3:
    case ColourRole::PopupWord4:
        return ImGui::GetColorU32(p.popupWord[static_cast<int>(role) - static_cast<int>(ColourRole::PopupWord0)]);
    case ColourRole::Accent:
        return ImGui::GetColorU32(p.accentText);
    case ColourRole::Ink:
    default:
        return ImGui::GetColorU32(ImGuiCol_Text);
    }
}

ImVec2 add(const ImVec2 &a, const Vec2 &b)
{
    return ImVec2(a.x + b.x, a.y + b.y);
}

/// One glyph as a textured quad, upright or turned a quarter turn clockwise
/// about its cell's centre. The atlas has no vertical alternates; this is
/// how ー and 〜 stand in a column (research R1).
void drawGlyph(ImDrawList *draw, ImFont *font, ImFontBaked *baked, const Cell &cell, const ImVec2 &origin, ImU32 colour)
{
    const ImFontGlyph *glyph = baked->FindGlyph(static_cast<ImWchar>(cell.codepoint));
    if (glyph == nullptr || !glyph->Visible)
    {
        return;
    }
    const ImVec2 at = add(origin, cell.pos);
    if (!cell.rotate)
    {
        draw->AddImageQuad(font->ContainerAtlas->TexRef, ImVec2(at.x + glyph->X0, at.y + glyph->Y0),
                           ImVec2(at.x + glyph->X1, at.y + glyph->Y0), ImVec2(at.x + glyph->X1, at.y + glyph->Y1),
                           ImVec2(at.x + glyph->X0, at.y + glyph->Y1), ImVec2(glyph->U0, glyph->V0),
                           ImVec2(glyph->U1, glyph->V0), ImVec2(glyph->U1, glyph->V1), ImVec2(glyph->U0, glyph->V1),
                           colour);
        return;
    }
    // Clockwise in screen space (y down): (x, y) about the centre → (-y, x).
    const ImVec2 centre(at.x + cell.size.x * 0.5f, at.y + cell.size.y * 0.5f);
    const auto turn = [&](float gx, float gy)
    {
        const float rx = at.x + gx - centre.x;
        const float ry = at.y + gy - centre.y;
        return ImVec2(centre.x - ry, centre.y + rx);
    };
    draw->AddImageQuad(font->ContainerAtlas->TexRef, turn(glyph->X0, glyph->Y0), turn(glyph->X1, glyph->Y0),
                       turn(glyph->X1, glyph->Y1), turn(glyph->X0, glyph->Y1), ImVec2(glyph->U0, glyph->V0),
                       ImVec2(glyph->U1, glyph->V0), ImVec2(glyph->U1, glyph->V1), ImVec2(glyph->U0, glyph->V1),
                       colour);
}

} // namespace

Measure measureWithCurrentFont()
{
    Measure m;
    ImFont *font = ImGui::GetFont();
    m.width = [font](std::string_view text, float size)
    { return font->CalcTextSizeA(size, FLT_MAX, 0.0f, text.data(), text.data() + text.size()).x; };
    m.lineHeight = 1.0f; // ImGui: a line is as tall as the font size
    return m;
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
    int lastToken = -1;
    for (const WordRect &rect : layout.words)
    {
        const bool actionable = rect.token >= 0 && rect.token < static_cast<int>(tokens.size()) &&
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
        if (rect.token < 0 || rect.token >= static_cast<int>(tokens.size()))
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
        const int span = first.token >= 0 && first.token < static_cast<int>(tokens.size())
                             ? tokens[static_cast<std::size_t>(first.token)].span
                             : -1;
        std::size_t j = i + 1;
        while (span >= 0 && j < layout.words.size() && layout.words[j].line == first.line &&
               layout.words[j].token < static_cast<int>(tokens.size()) &&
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

    // ── 4. The glyphs ───────────────────────────────────────────────────
    ImFontBaked *baked = font->GetFontBaked(layout.fontSize);
    for (std::size_t i = 0; i < layout.cells.size();)
    {
        const Cell &first = layout.cells[i];
        const Token *token = first.token >= 0 && first.token < static_cast<int>(tokens.size())
                                 ? &tokens[static_cast<std::size_t>(first.token)]
                                 : nullptr;
        const ImU32 colour = colourOf(token ? token->role : ColourRole::Ink);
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
                const char *begin = token->text.data() + first.byteBegin;
                const char *end = token->text.data() + layout.cells[j - 1].byteEnd;
                draw->AddText(font, layout.fontSize, add(at, first.pos), colour, begin, end);
            }
            i = j;
            continue;
        }
        drawGlyph(draw, font, baked, first, at, colour);
        ++i;
    }

    // ── 5. Ruby ─────────────────────────────────────────────────────────
    const ImU32 rubyColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    const float rubySize = layout.fontSize * layout.rubyScale;
    for (const RubyRun &run : layout.ruby)
    {
        for (std::size_t s = 0; s < run.segments.size() && s < run.positions.size(); ++s)
        {
            if (run.segments[s].furigana.empty())
            {
                continue;
            }
            draw->AddText(font, rubySize, add(at, run.positions[s]), rubyColour, run.segments[s].furigana.c_str());
        }
    }

    ImGui::PopID();
    return out;
}

} // namespace JText
