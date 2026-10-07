/**
 * @file kaiwa_theme.cc
 * @brief The palette, and its mapping onto ImGuiStyle.
 */

#include "kaiwa_theme.hh"

#include "imgui_internal.h" // the current window: its flags, and where a clipped button sat

#include "glad/glad.h"
#include "settings/manager.hh"
#include "metrics/profiler.hh"
#include "ui_tasks.hh"

#include <cstdint>
#include <algorithm>
#include <cstdarg>
#include <cstdio>

namespace
{
constexpr ImVec4 rgb(int32_t hex)
{
    return ImVec4(static_cast<float>((hex >> 16) & 0xFF) / 255.0f, static_cast<float>((hex >> 8) & 0xFF) / 255.0f,
                  static_cast<float>(hex & 0xFF) / 255.0f, 1.0f);
}

ImVec4 alpha(const ImVec4 &c, float a)
{
    return ImVec4(c.x, c.y, c.z, a);
}

/// Paper with ink on it.
const KaiwaPalette kLight = {
    /* ground      */ rgb(0xF7F3EA),
    /* surface     */ rgb(0xFFFDF7),
    /* surfaceAlt  */ rgb(0xEFE9DB),
    /* ink         */ rgb(0x1A2030),
    /* inkSoft     */ rgb(0x4A5063),
    /* line        */ rgb(0xD9D2C2),
    /* accent      */ rgb(0xB08A2E),
    /* accentHover */ rgb(0xC99F3C),
    /* accentInk   */ rgb(0x1A2030),
    // Same hue and saturation as accent, value 0.690 -> 0.507. The fill gold
    // reaches only 2.91:1 on ground as text; this is 4.97:1. Measured, not
    // eyeballed - tools/check_contrast.py.
    /* accentText  */ rgb(0x816522),
    /* success     */ rgb(0x3A6B32),
    /* warning     */ rgb(0x8A6A1F),
    /* danger      */ rgb(0xA0453E),
    // Spec 022 FR-013. Measured on all three grounds by
    // tools/check_contrast.py, like every other text role.
    /* wordNew      */ rgb(0x1B4FA8),
    /* wordLearning */ rgb(0x8A5A12),
    // Deliberately the inkSoft tone: a known word is not marked, it just
    // reads. Kept as its own role so the strip never hard-codes "use the
    // secondary colour here" and the decision stays visible.
    /* wordKnown    */ rgb(0x4A5063),
    // The words of an example sentence; see the header.
    {
        /* exampleWord0 */ rgb(0x1B4FA8),
        /* exampleWord1 */ rgb(0x2E6B2B),
        /* exampleWord2 */ rgb(0x7A2F8C),
        /* exampleWord3 */ rgb(0x9C4A1A),
        /* exampleWord4 */ rgb(0x11636B),
    },
    // The popups, over the screen: the same in both themes.
    /* popupGround */ rgb(0x141414),
    /* popupFrame  */ rgb(0x00FF64),
    /* popupInk    */ rgb(0xFFFFFF),
    {
        /* popupWord0 */ rgb(0x8CBEFF),
        /* popupWord1 */ rgb(0x93D993),
        /* popupWord2 */ rgb(0xD9A3F2),
        /* popupWord3 */ rgb(0xF2A874),
        /* popupWord4 */ rgb(0x7FD5DC),
    },
};

/// The board with paper on it.
const KaiwaPalette kDark = {
    /* ground      */ rgb(0x1A2030),
    /* surface     */ rgb(0x262E42),
    /* surfaceAlt  */ rgb(0x222A3E),
    /* ink         */ rgb(0xEDE9DE),
    /* inkSoft     */ rgb(0xA7ACBE),
    /* line        */ rgb(0x39415A),
    /* accent      */ rgb(0xD4AC52),
    /* accentHover */ rgb(0xE3C169),
    /* accentInk   */ rgb(0x1A2030),
    // Unchanged from accent: on the dark grounds the fill gold is already
    // 7.60:1 / 6.33:1 / 6.69:1 as text. Only the light theme needed a
    // separate value, but the role exists in both so call sites do not
    // branch on the theme.
    /* accentText  */ rgb(0xD4AC52),
    /* success     */ rgb(0x6BAF5E),
    // Was #D4AC52 - byte-identical to accent, so the palette named two roles
    // and painted one, and a warning was indistinguishable from the colour
    // that marks interactive elements (UI-COLOR-004). This is a true amber at
    // hue 32 deg: 9.5 deg off the gold, 27 deg off danger's red, and 9.10:1
    // on ground.
    //
    // It is NOT distinguishable from accent in greyscale (1.20:1), and no
    // colour would be: on a dark ground an amber warning and a gold accent
    // both have to be bright. That is why status also carries a glyph - see
    // statusGlyph() in kaiwa_theme.hh.
    /* warning     */ rgb(0xFFB259),
    // Was #D4756C: 4.23:1 on surface, under the 4.5:1 floor, and `danger` is
    // the colour error messages are drawn in - the text that most needs to
    // be readable. Value 0.831 -> 0.861, hue and saturation untouched, which
    // takes it to 4.52:1 there and 5.42:1 on ground.
    /* danger      */ rgb(0xDC7970),
    // Spec 022 FR-013, dark. Same roles, same reasoning as the light
    // theme above; wordKnown is this theme's inkSoft.
    /* wordNew      */ rgb(0x8CBEFF),
    /* wordLearning */ rgb(0xE9BE6A),
    /* wordKnown    */ rgb(0xA7ACBE),
    {
        /* exampleWord0 */ rgb(0x8CBEFF),
        /* exampleWord1 */ rgb(0x93D993),
        /* exampleWord2 */ rgb(0xD9A3F2),
        /* exampleWord3 */ rgb(0xF2A874),
        /* exampleWord4 */ rgb(0x7FD5DC),
    },
    // The popups, over the screen: the same in both themes.
    /* popupGround */ rgb(0x141414),
    /* popupFrame  */ rgb(0x00FF64),
    /* popupInk    */ rgb(0xFFFFFF),
    {
        /* popupWord0 */ rgb(0x8CBEFF),
        /* popupWord1 */ rgb(0x93D993),
        /* popupWord2 */ rgb(0xD9A3F2),
        /* popupWord3 */ rgb(0xF2A874),
        /* popupWord4 */ rgb(0x7FD5DC),
    },
};

KaiwaThemeMode g_mode = KaiwaThemeMode::Light;
const KaiwaPalette *g_palette = &kLight;
} // namespace

const KaiwaPalette &kaiwaTheme()
{
    return *g_palette;
}

// ── Status: colour AND a glyph, because colour alone is not enough ───────

const char *kaiwaStatusGlyph(KaiwaStatus status)
{
    RECORD_CALL();
    switch (status)
    {
    case KaiwaStatus::Success:
        return "\xE2\x9C\x93"; // U+2713 CHECK MARK
    case KaiwaStatus::Warning:
        return "\xE2\x9A\xA0"; // U+26A0 WARNING SIGN
    case KaiwaStatus::Danger:
        return "\xC3\x97"; // U+00D7 MULTIPLICATION SIGN
    }
    return "";
}

const ImVec4 &kaiwaStatusColour(KaiwaStatus status)
{
    RECORD_CALL();
    const KaiwaPalette &p = *g_palette;
    switch (status)
    {
    case KaiwaStatus::Success:
        return p.success;
    case KaiwaStatus::Warning:
        return p.warning;
    case KaiwaStatus::Danger:
        return p.danger;
    }
    return p.ink;
}

void kaiwaStatusText(KaiwaStatus status, std::string_view text)
{
    RECORD_CALL();
    std::string line = kaiwaStatusGlyph(status);
    line += ' ';
    line += text;
    // Wrapped at the window's edge: a status is a sentence, and the Anki
    // browser's ran off the right in English already (spec 024, FR-009).
    // Not in a window that sizes itself to its content - there the
    // window grows to the line instead.
    const bool wrap = (ImGui::GetCurrentWindow()->Flags & ImGuiWindowFlags_AlwaysAutoResize) == 0;
    ImGui::PushStyleColor(ImGuiCol_Text, kaiwaStatusColour(status));
    if (wrap)
    {
        ImGui::PushTextWrapPos(0.0f);
    }
    ImGui::TextUnformatted(line.c_str());
    if (wrap)
    {
        ImGui::PopTextWrapPos();
    }
    ImGui::PopStyleColor();
}

void kaiwaHint(std::string_view text)
{
    RECORD_CALL();
    ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(text.data(), text.data() + text.size());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
}

void kaiwaLabelValue(const char *label, std::string_view value)
{
    RECORD_CALL();
    ImGui::TableNextRow();
    ImGui::TableSetColumnIndex(0);
    ImGui::PushStyleColor(ImGuiCol_Text, kaiwaTheme().inkSoft);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::TableSetColumnIndex(1);
    ImGui::TextUnformatted(value.data(), value.data() + value.size());
}

KaiwaThemeMode kaiwaThemeMode()
{
    return g_mode;
}

const char *kaiwaThemeName(KaiwaThemeMode mode)
{
    return mode == KaiwaThemeMode::Dark ? "dark" : "light";
}

KaiwaThemeMode kaiwaThemeFromName(const std::string &name)
{
    return name == "dark" ? KaiwaThemeMode::Dark : KaiwaThemeMode::Light;
}

void kaiwaSetPalette(KaiwaThemeMode mode)
{
    RECORD_CALL();
    g_mode = mode;
    g_palette = (mode == KaiwaThemeMode::Dark) ? &kDark : &kLight;
}

KaiwaUI::ScopedPalette::ScopedPalette(KaiwaThemeMode mode) : previous_(kaiwaThemeMode())
{
    RECORD_CALL();
    if (mode == previous_)
    {
        return;
    }
    style_ = ImGui::GetStyle();
    changed_ = true;
    applyKaiwaTheme(mode);
}

KaiwaUI::ScopedPalette::~ScopedPalette()
{
    if (!changed_)
    {
        return;
    }
    kaiwaSetPalette(previous_);
    ImGui::GetStyle() = style_;
}

void applyKaiwaTheme(KaiwaThemeMode mode)
{
    RECORD_CALL();
    kaiwaSetPalette(mode);
    const KaiwaPalette &p = *g_palette;

    ImGuiStyle &s = ImGui::GetStyle();

    // Geometry first. The 8px radius is the game's tile radius: the tiles are
    // the strongest shape in the product, so everything else echoes them
    // rather than inventing a second language.
    s.WindowRounding = 8.0f;
    s.ChildRounding = 8.0f;
    s.FrameRounding = 6.0f;
    s.PopupRounding = 8.0f;
    s.ScrollbarRounding = 8.0f;
    s.GrabRounding = 6.0f;
    s.TabRounding = 6.0f;

    s.WindowBorderSize = 0.0f;
    s.ChildBorderSize = 1.0f;
    s.FrameBorderSize = 1.0f;
    s.PopupBorderSize = 1.0f;

    s.WindowPadding = ImVec2(22, 20);
    s.FramePadding = ImVec2(12, 7);
    s.ItemSpacing = ImVec2(10, 9);
    s.ItemInnerSpacing = ImVec2(8, 6);
    s.CellPadding = ImVec2(8, 6);
    s.ScrollbarSize = 12.0f;
    s.GrabMinSize = 12.0f;
    s.SeparatorTextBorderSize = 1.0f;
    s.SeparatorTextPadding = ImVec2(0, 6);

    ImVec4 *c = s.Colors;
    c[ImGuiCol_Text] = p.ink;
    c[ImGuiCol_TextDisabled] = p.inkSoft;
    c[ImGuiCol_WindowBg] = p.ground;
    c[ImGuiCol_ChildBg] = p.surface;
    c[ImGuiCol_PopupBg] = p.surface;
    c[ImGuiCol_Border] = p.line;
    c[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);

    c[ImGuiCol_FrameBg] = p.surfaceAlt;
    c[ImGuiCol_FrameBgHovered] = alpha(p.accent, 0.18f);
    c[ImGuiCol_FrameBgActive] = alpha(p.accent, 0.28f);

    c[ImGuiCol_TitleBg] = p.surface;
    c[ImGuiCol_TitleBgActive] = p.surface;
    c[ImGuiCol_TitleBgCollapsed] = p.surface;
    c[ImGuiCol_MenuBarBg] = p.surface;

    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_ScrollbarGrab] = p.line;
    c[ImGuiCol_ScrollbarGrabHovered] = p.inkSoft;
    c[ImGuiCol_ScrollbarGrabActive] = p.accent;

    c[ImGuiCol_CheckMark] = p.accent;
    c[ImGuiCol_SliderGrab] = p.accent;
    c[ImGuiCol_SliderGrabActive] = p.accentHover;

    // Neutral buttons on purpose. Emphasis is a scarce resource: gold belongs
    // to kaiwaPrimaryButton and nothing else, or the eye has nowhere to land.
    c[ImGuiCol_Button] = p.surfaceAlt;
    c[ImGuiCol_ButtonHovered] = alpha(p.accent, 0.22f);
    c[ImGuiCol_ButtonActive] = alpha(p.accent, 0.34f);

    c[ImGuiCol_Header] = alpha(p.accent, 0.16f);
    c[ImGuiCol_HeaderHovered] = alpha(p.accent, 0.26f);
    c[ImGuiCol_HeaderActive] = alpha(p.accent, 0.34f);

    c[ImGuiCol_Separator] = p.line;
    c[ImGuiCol_SeparatorHovered] = p.accent;
    c[ImGuiCol_SeparatorActive] = p.accent;

    c[ImGuiCol_ResizeGrip] = alpha(p.inkSoft, 0.35f);
    c[ImGuiCol_ResizeGripHovered] = alpha(p.accent, 0.60f);
    c[ImGuiCol_ResizeGripActive] = p.accent;

    c[ImGuiCol_Tab] = p.surfaceAlt;
    c[ImGuiCol_TabHovered] = alpha(p.accent, 0.26f);
    c[ImGuiCol_TabSelected] = p.surface;
    c[ImGuiCol_TabSelectedOverline] = p.accent;
    c[ImGuiCol_TabDimmed] = p.surfaceAlt;
    c[ImGuiCol_TabDimmedSelected] = p.surface;
    c[ImGuiCol_TabDimmedSelectedOverline] = p.line;

    c[ImGuiCol_PlotLines] = p.accent;
    c[ImGuiCol_PlotLinesHovered] = p.accentHover;
    c[ImGuiCol_PlotHistogram] = p.accent;
    c[ImGuiCol_PlotHistogramHovered] = p.accentHover;

    c[ImGuiCol_TableHeaderBg] = p.surfaceAlt;
    c[ImGuiCol_TableBorderStrong] = p.line;
    c[ImGuiCol_TableBorderLight] = alpha(p.line, 0.6f);
    c[ImGuiCol_TableRowBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_TableRowBgAlt] = alpha(p.inkSoft, 0.05f);

    c[ImGuiCol_TextSelectedBg] = alpha(p.accent, 0.35f);
    c[ImGuiCol_DragDropTarget] = p.accent;
    c[ImGuiCol_NavCursor] = p.accent;
    c[ImGuiCol_NavWindowingHighlight] = p.accent;
    c[ImGuiCol_NavWindowingDimBg] = alpha(p.ink, 0.35f);
    c[ImGuiCol_ModalWindowDimBg] = alpha(p.ink, 0.55f);
}

void applyKaiwaThemeFromSettings()
{
    RECORD_CALL();
    applyKaiwaTheme(kaiwaThemeFromName(Settings::SettingsManager::get().getUiTheme()));
}

void kaiwaReapplyTheme()
{
    RECORD_CALL();
    applyKaiwaTheme(g_mode);
}

void setKaiwaTheme(KaiwaThemeMode mode)
{
    RECORD_CALL();
    auto &settings = Settings::SettingsManager::get();
    settings.setUiTheme(kaiwaThemeName(mode));
    // Written in the background: the UI thread only draws (2026-10-06).
    KaiwaUI::Tasks::saveSettings();
    applyKaiwaTheme(mode);
}

void kaiwaClearToGround()
{
    RECORD_CALL();
    const ImVec4 &g = kaiwaTheme().ground;
    glClearColor(g.x, g.y, g.z, 1.0f);
}

void kaiwaSectionHeader(const char *label, float bodyScale)
{
    RECORD_CALL();
    const KaiwaPalette &p = kaiwaTheme();
    ImGui::Spacing();
    ImGui::SetWindowFontScale(bodyScale * 1.25f);
    ImGui::PushStyleColor(ImGuiCol_Text, p.ink);
    ImGui::TextUnformatted(label);
    ImGui::PopStyleColor();
    ImGui::SetWindowFontScale(bodyScale);

    // A hairline the width of the content, drawn rather than Separator()'d so
    // it sits tight under the label instead of a full item-spacing away.
    const ImVec2 min = ImGui::GetItemRectMin();
    const float width = ImGui::GetContentRegionAvail().x;
    const float y = ImGui::GetItemRectMax().y + 4.0f;
    ImGui::GetWindowDrawList()->AddLine(ImVec2(min.x, y), ImVec2(min.x + width, y), ImGui::GetColorU32(p.line), 1.0f);
    ImGui::Dummy(ImVec2(0, 6));
}

namespace
{
#ifdef KAIWA_UI_TESTS
std::vector<KaiwaClippedLabel> g_clipped;
#endif

/// The label's own width plus the frame padding either side.
float labelWidth(const char *label)
{
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.0f;
}

/// `size` with its width treated as a minimum (spec 024, FR-009).
ImVec2 fitted(const char *label, const ImVec2 &size)
{
    ImVec2 out = size;
    if (size.x > 0.0f)
    {
        out.x = (std::max)(size.x, labelWidth(label));
    }
    // A height is a minimum too: 30 px held a label at the size it was
    // tried at, and cut it in half in a window drawn at full font size.
    if (size.y > 0.0f)
    {
        out.y = (std::max)(size.y, ImGui::GetFrameHeight());
    }
    return out;
}

/// Records the button just drawn if its label did not fit it.
void noteFit(const char *label)
{
#ifdef KAIWA_UI_TESTS
    const float needed = labelWidth(label);
    const float width = ImGui::GetItemRectSize().x;
    if (width + 0.5f < needed || ImGui::GetItemRectSize().y + 0.5f < ImGui::GetFontSize())
    {
        const std::string_view full(label);
        g_clipped.push_back(
            {ImGui::GetCurrentWindow()->Name, std::string(full.substr(0, full.find("##"))), needed, width});
    }
#else
    (void)label;
#endif
}

bool themedButton(const char *label, const ImVec2 &size, const ImVec4 &bg, const ImVec4 &hover, const ImVec4 &fg,
                  const ImVec4 &border)
{
    ImGui::PushStyleColor(ImGuiCol_Button, bg);
    ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hover);
    ImGui::PushStyleColor(ImGuiCol_ButtonActive, hover);
    ImGui::PushStyleColor(ImGuiCol_Text, fg);
    ImGui::PushStyleColor(ImGuiCol_Border, border);
    const bool pressed = ImGui::Button(label, fitted(label, size));
    noteFit(label);
    ImGui::PopStyleColor(5);
    return pressed;
}
} // namespace

bool kaiwaPrimaryButton(const char *label, const ImVec2 &size)
{
    RECORD_CALL();
    const KaiwaPalette &p = kaiwaTheme();
    return themedButton(label, size, p.accent, p.accentHover, p.accentInk, p.accent);
}

bool kaiwaButton(const char *label, const ImVec2 &size)
{
    RECORD_CALL();
    const bool pressed = ImGui::Button(label, fitted(label, size));
    noteFit(label);
    return pressed;
}

float kaiwaSpeakerButtonWidth()
{
    return ImGui::GetFontSize() + ImGui::GetStyle().FramePadding.x * 2.0f;
}

bool kaiwaSpeakerButton(const char *id)
{
    RECORD_CALL();
    // A SmallButton's frame: as tall as the text beside it, no padding above
    // or below, so the row's buttons line up.
    const float height = ImGui::GetFontSize();
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(ImGui::GetStyle().FramePadding.x, 0.0f));
    const bool pressed = ImGui::Button(id, ImVec2(kaiwaSpeakerButtonWidth(), height));
    ImGui::PopStyleVar();

    // The box and cone of a loudspeaker, and two waves leaving it.
    const ImVec2 min = ImGui::GetItemRectMin();
    const ImVec2 max = ImGui::GetItemRectMax();
    const float s = height * 0.72f;
    const float left = (min.x + max.x) * 0.5f - s * 0.45f;
    const float cy = (min.y + max.y) * 0.5f;
    const float neck = left + s * 0.24f;
    const float mouth = left + s * 0.48f;
    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    const float stroke = std::max(1.0f, height * 0.08f);
    ImDrawList *draw = ImGui::GetWindowDrawList();
    draw->AddRectFilled(ImVec2(left, cy - s * 0.15f), ImVec2(neck, cy + s * 0.15f), ink);
    draw->AddQuadFilled(ImVec2(neck, cy - s * 0.15f), ImVec2(mouth, cy - s * 0.38f), ImVec2(mouth, cy + s * 0.38f),
                        ImVec2(neck, cy + s * 0.15f), ink);
    for (const float radius : {s * 0.2f, s * 0.42f})
    {
        draw->PathArcTo(ImVec2(mouth, cy), radius, -0.8f, 0.8f);
        draw->PathStroke(ink, ImDrawFlags_None, stroke);
    }
    return pressed;
}

#ifdef KAIWA_UI_TESTS
std::vector<KaiwaClippedLabel> kaiwaTakeClippedLabels()
{
    RECORD_CALL();
    std::vector<KaiwaClippedLabel> out;
    out.swap(g_clipped);
    return out;
}
#endif

bool kaiwaSecondaryButton(const char *label, const ImVec2 &size)
{
    RECORD_CALL();
    const KaiwaPalette &p = kaiwaTheme();
    ImVec4 hover = p.accent;
    hover.w = 0.20f;
    return themedButton(label, size, p.surfaceAlt, hover, p.ink, p.line);
}

bool kaiwaBeginCard(const char *id, const ImVec2 &size, float bodyScale)
{
    RECORD_CALL();
    const KaiwaPalette &p = kaiwaTheme();
    ImGui::PushStyleColor(ImGuiCol_ChildBg, p.surface);
    ImGui::PushStyleColor(ImGuiCol_Border, p.line);
    ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 8.0f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(16, 14));

    ImGuiChildFlags flags = ImGuiChildFlags_Borders;
    if (size.y <= 0.0f)
    {
        // Fit the contents. Note this is NOT the same as passing 0 to
        // BeginChild on its own, which means "fill the remaining region" and
        // would swallow whatever should follow the card.
        flags |= ImGuiChildFlags_AutoResizeY;
    }

    const bool open = ImGui::BeginChild(id, size, flags);
    if (open)
    {
        ImGui::SetWindowFontScale(bodyScale);
    }
    return open;
}

void kaiwaEndCard()
{
    RECORD_CALL();
    ImGui::EndChild();
    ImGui::PopStyleVar(2);
    ImGui::PopStyleColor(2);
}
