/**
 * @file popup_draw.cc
 * @brief Drawing the popups (spec 031 T014). See the header.
 */

#include "popup_draw.hh"

#include "imgui_internal.h"
#include "kaiwa_theme.hh"
#include "logger/log.hpp"

#include <cstdint>
#include <algorithm>

namespace KaiwaUI::Popups
{

namespace
{
constexpr float kPad = 4.0f; ///< The box's padding, kBoxPad in the overlay.
} // namespace

std::vector<JText::Token> tokensOf(const Model &model)
{
    std::vector<JText::Token> tokens;
    tokens.reserve(model.words.size());
    int32_t hue = 0;
    for (const auto &word : model.words)
    {
        JText::Token token;
        token.text = word.text;
        token.actionable = word.word;
        token.span = word.span;
        // Five hues cycled over the words that are words, so neighbours
        // differ - the palette role the card's examples use, measured on
        // the popup's ground like every other text role.
        token.role = word.word ? static_cast<JText::ColourRole>(static_cast<int32_t>(JText::ColourRole::PopupWord0) +
                                                                (hue++ % KaiwaPalette::kExampleWords))
                               : JText::ColourRole::Ink;
        tokens.push_back(std::move(token));
    }
    return tokens;
}

Seen drawOne(const std::string &id, int32_t index, const Model &model, const std::vector<JText::Token> &tokens,
             ImVec2 pos, ImVec2 size, float opacity, Host host, bool front, LayoutCache &cache)
{
    const KaiwaPalette &palette = kaiwaTheme();
    Seen seen;
    ImGui::PushStyleColor(ImGuiCol_WindowBg, palette.popupGround);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, palette.popupGround);
    ImGui::PushStyleColor(ImGuiCol_Border, palette.popupFrame);
    ImGui::PushStyleColor(ImGuiCol_Text, palette.popupInk);
    // The whole popup at the result opacity - ground, frame and words - as
    // the layered RichEdit windows were (LWA_ALPHA): every colour the widget
    // takes goes through GetColorU32, which applies it.
    ImGui::PushStyleVar(ImGuiStyleVar_Alpha, opacity);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildBorderSize, 2.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(kPad, kPad));
    constexpr ImGuiWindowFlags kFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                        ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoScrollbar |
                                        ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoFocusOnAppearing |
                                        ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoBringToFrontOnFocus;
    bool open = false;
    if (host == Host::Window)
    {
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always);
        ImGui::SetNextWindowSize(size, ImGuiCond_Always);
        open = ImGui::Begin(id.c_str(), nullptr, kFlags);
    }
    else
    {
        ImGui::SetCursorScreenPos(pos);
        open = ImGui::BeginChild(id.c_str(), size, ImGuiChildFlags_Borders | ImGuiChildFlags_AlwaysUseWindowPadding,
                                 kFlags);
    }
    if (open)
    {
        if (front && host == Host::Window)
        {
            // In the app the host is a topmost window over the card; in the
            // test host both are windows of one context, so the popups are
            // kept in front here instead.
            ImGui::BringWindowToDisplayFront(ImGui::GetCurrentWindow());
        }
        if (!cache.layout || cache.context != ImGui::GetCurrentContext())
        {
            JText::Request request;
            request.tokens = tokens;
            request.direction = model.vertical ? JText::Direction::Vertical : JText::Direction::Horizontal;
            // Fit the recognised box itself: the window is the box plus its
            // padding, so the drawing area is the box (R4).
            request.fit = {(std::max)(1.0f, size.x - 2.0f * kPad), (std::max)(1.0f, size.y - 2.0f * kPad)};
            request.lineGap = 0.0f;
            cache.layout = JText::layout(request, JText::measureWithCurrentFont());
            cache.context = ImGui::GetCurrentContext();
            LOG_INFO("Popup[{}]: {}, {} words, {:.0f} px, {:.0f}x{:.0f} at {},{}\n", index,
                     model.vertical ? "vertical" : "horizontal", tokens.size(), cache.layout->fontSize, size.x, size.y,
                     model.box.left, model.box.top);
        }
        const ImVec2 at(ImGui::GetWindowPos().x + kPad, ImGui::GetWindowPos().y + kPad);
        const JText::Interaction interaction = JText::draw("w", *cache.layout, tokens, at);
        seen.hovered = interaction.hovered;
        seen.clicked = interaction.clicked;
        // A click on the popup's own ground, outside every word: the whole
        // line, as clicking the RichEdit's border did.
        seen.background = interaction.clicked < 0 && ImGui::IsWindowHovered(ImGuiHoveredFlags_None) &&
                          ImGui::IsMouseClicked(ImGuiMouseButton_Left);
    }
    if (host == Host::Window)
    {
        ImGui::End();
    }
    else
    {
        ImGui::EndChild();
    }
    ImGui::PopStyleVar(6);
    ImGui::PopStyleColor(4);
    return seen;
}

void drawSet(const std::vector<Model> &models, ImVec2 origin, float opacity, const Sink &sink, SetState &state)
{
    state.layouts.resize(models.size());
    std::string hovered;
    for (std::size_t p = 0; p < models.size(); ++p)
    {
        const Model &model = models[p];
        const PopupHost::Rect &box = model.box;
        const ImVec2 pos(origin.x + static_cast<float>(box.left), origin.y + static_cast<float>(box.top));
        const ImVec2 size(static_cast<float>(box.right - box.left), static_cast<float>(box.bottom - box.top));
        const auto tokens = tokensOf(model);
        const Seen seen = drawOne("##set" + std::to_string(p), static_cast<int32_t>(p), model, tokens, pos, size,
                                  opacity, Host::Child,
                                  /*front=*/false, state.layouts[p]);
        const auto wordAt = [&model](int32_t index) -> const PopupInteraction::Word *
        {
            return index >= 0 && static_cast<std::size_t>(index) < model.words.size()
                       ? &model.words[static_cast<std::size_t>(index)]
                       : nullptr;
        };
        if (const auto *word = wordAt(seen.clicked); word != nullptr && word->word && sink.clicked)
        {
            sink.clicked(*word);
        }
        if (const auto *word = wordAt(seen.hovered); word != nullptr && word->word)
        {
            hovered = std::to_string(p) + ":" + std::to_string(seen.hovered);
            if (hovered != state.hovered && sink.pointed)
            {
                sink.pointed(*word);
            }
        }
    }
    state.hovered = hovered;
}

} // namespace KaiwaUI::Popups
