/**
 * @file kaiwa_theme.hh
 * @brief One palette for the whole application, in light or dark.
 *
 * KaiwaLens had no style at all: every window ran Dear ImGui's built-in dark
 * theme over a flat 0.78 grey clear colour, which is what made the welcome and
 * download screens look unfinished.
 *
 * The palette is the project's visual language - paper tiles (#F7F3EA)
 * carrying ink glyphs (#1A2030), gold (#B08A2E) for emphasis, over a navy
 * board (#262E42) - and that language is already a light/dark pair. Light is
 * paper with ink on it; dark is the board with paper on it. Same accent
 * either way, because a mid-tone gold is legible on both.
 *
 * Light is the default (field request).
 */
#pragma once

#include "imgui.h"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

enum class KaiwaThemeMode
{
    Light,
    Dark
};

/// The colours a screen should paint with. Named by ROLE, not by hue, so the
/// same call sites work in both themes - "ink" is legible on "ground" by
/// construction, whichever way round they happen to be.
struct KaiwaPalette
{
    ImVec4 ground;      ///< Window background, and the GL clear colour.
    ImVec4 surface;     ///< A raised card sitting on the ground.
    ImVec4 surfaceAlt;  ///< Inset fill: inputs, wells, progress troughs.
    ImVec4 ink;         ///< Primary text.
    ImVec4 inkSoft;     ///< Secondary text, captions, licences.
    ImVec4 line;        ///< Borders and separators.
    ImVec4 accent;      ///< Gold. Emphasis, and exactly one primary action.
    ImVec4 accentHover; ///< Gold, lifted.
    ImVec4 accentInk;   ///< Text ON accent - dark in both themes; gold is a mid-tone.
    /// Gold used AS TEXT, on ground/surface/surfaceAlt.
    ///
    /// Not the same colour as `accent`, and the difference is measured. A
    /// mid-tone gold reads well as a FILL on paper but only reaches 2.91:1
    /// against it as text, against the 4.5:1 floor `UI-COLOR-001` sets — so
    /// the light theme needs a darker gold for text than for buttons. In
    /// dark the fill gold already clears the floor comfortably (7.60:1 on
    /// ground) and this is the same value.
    ///
    /// Use this for `TextColored`/`ImGuiCol_Text`; use `accent` for fills,
    /// borders and bars. `tools/check_contrast.py` measures both.
    ImVec4 accentText;
    ImVec4 success;
    ImVec4 warning;
    ImVec4 danger;

    // How well the learner knows a word, painted on the word itself
    // (spec 022, FR-013). Three roles rather than three literals because
    // the reading strip colours every token, and a literal there would be
    // a colour nobody could find again.
    //
    // The convention is the reference UX's own (languagereactor.com):
    // blue for a word not met before, amber for one in progress, and for
    // a known word the ordinary secondary-text tone - known words are
    // UNMARKED, which is the point. That also gives the set a non-colour
    // channel: marked against unmarked survives greyscale even where blue
    // against amber does not (UI-COLOR-003, and the same limit NC-7
    // records for the status colours).
    ImVec4 wordNew;
    ImVec4 wordLearning;
    ImVec4 wordKnown;

    /// The words of an example sentence on the card, cycled in this order
    /// so neighbours differ - what the popups do to a captured line, on
    /// the card's own ground (field report, 2026-09-25). Five, like the
    /// popups' palette; text roles, measured on every ground by
    /// tools/check_contrast.py like the rest.
    static constexpr int32_t kExampleWords = 5;
    ImVec4 exampleWord[kExampleWords];

    /// The capture popups' own colours (spec 025 US2). They sit over the
    /// screen, not on the application's ground, so they are the same in
    /// both themes: the dark ground the RichEdit windows painted, a green
    /// frame, light ink, and five hues for the words measured on that
    /// ground - the light theme's example hues would be dark on dark.
    ImVec4 popupGround;
    ImVec4 popupFrame;
    ImVec4 popupInk;
    ImVec4 popupWord[kExampleWords];
};

/// What a status message means. Named rather than coloured at the call site,
/// so the colour and the glyph cannot disagree.
enum class KaiwaStatus
{
    Success,
    Warning,
    Danger
};

/// The mark that carries the state when colour cannot.
///
/// `UI-COLOR-003` requires state to survive greyscale, and the status
/// colours do not: measured, success against danger is 1.03:1 in light and
/// 1.13:1 in dark — the same shade of grey. Red-green colour deficiency is
/// the common kind, so "imported" and "failed" were indistinguishable for
/// those readers and in any greyscale screenshot.
///
/// No palette fixes that, because the rule is precisely that colour must not
/// be the only channel. These glyphs are the second one.
///
/// All three are verified present in NotoSansJP-Regular.ttf, and the UI
/// host's kaiwa_l10n test checks the live atlas draws them. A missing glyph
/// renders as nothing, which would quietly undo the whole point.
const char *kaiwaStatusGlyph(KaiwaStatus status);

/// The palette colour for a status.
const ImVec4 &kaiwaStatusColour(KaiwaStatus status);

/// Draw a status line: glyph, then the text, in the matching colour.
///
/// Use this rather than `TextColored(kaiwaTheme().danger, ...)` — going
/// through one function is what stops a new call site shipping colour-only
/// state again.
///
/// Finished text only: nothing in `text` is read as a format, so a '%' a
/// translator wrote stays a '%'. The printf-style form this replaced is
/// gone (spec 024, research R17 F12); a value goes in through
/// KaiwaUI::Text::fill.
void kaiwaStatusText(KaiwaStatus status, std::string_view text);

/// One row of a two-column label/value table, inside the caller's
/// BeginTable(id, 2). Aligned pairs were spaces in a format string
/// ("New version:     %s"), which only lines up in English and in a
/// fixed-width font (spec 024, research R17 F2, F14).
void kaiwaLabelValue(const char *label, std::string_view value);

/// A dimmed explanatory line that wraps at the window's edge. TextDisabled
/// does not wrap, so a long hint ran off the right of Settings in English
/// already - and a translation is longer (spec 024, FR-009).
void kaiwaHint(std::string_view text);

/// The active palette. Cheap: returns a reference to a static.
const KaiwaPalette &kaiwaTheme();

KaiwaThemeMode kaiwaThemeMode();

/// Choose the palette WITHOUT touching ImGuiStyle: the first half of
/// applyKaiwaTheme.
void kaiwaSetPalette(KaiwaThemeMode mode);

/// Rewrite ImGuiStyle from the palette. Safe to call between frames at any
/// time, which is what makes the settings selector apply instantly instead of
/// asking for a restart.
void applyKaiwaTheme(KaiwaThemeMode mode);

/// Read the persisted choice and apply it. Call once at startup, before the
/// first frame.
void applyKaiwaThemeFromSettings();

/// Re-apply the theme already chosen, without touching settings. Cheap enough
/// to call per frame; use this rather than applyKaiwaThemeFromSettings() in a
/// render loop, which would re-read the config sixty times a second.
void kaiwaReapplyTheme();

/// Persist the choice AND apply it.
void setKaiwaTheme(KaiwaThemeMode mode);

const char *kaiwaThemeName(KaiwaThemeMode mode);
KaiwaThemeMode kaiwaThemeFromName(const std::string &name);

/// glClearColor(ground) for the current theme. Every full-window screen should
/// call this instead of hardcoding a grey - that grey is why the app looked
/// like two different products.
void kaiwaClearToGround();

namespace KaiwaUI
{
/// The palette and the current context's style set to @p mode for as long
/// as this lives, the previous ones put back after (spec 031 research R10):
/// the tour's pretend Settings switch the pretend screen's theme and never
/// the learner's. Nothing is saved; nothing else may draw meanwhile.
class ScopedPalette
{
  public:
    explicit ScopedPalette(KaiwaThemeMode mode);
    ~ScopedPalette();
    ScopedPalette(const ScopedPalette &) = delete;
    ScopedPalette &operator=(const ScopedPalette &) = delete;

  private:
    KaiwaThemeMode previous_;
    ImGuiStyle style_;
    bool changed_ = false;
};
} // namespace KaiwaUI

// ── Small painters, so the styled screens do not each reinvent them ──────

/// Text at @p factor times the size in force. Pairs with ImGui::PopFont(),
/// which must come before the window's End().
///
/// The fonts are sized at 2x (style.FontScaleMain, see main.cc), so a screen
/// pushes 0.5 once after its Begin() for body copy. Unlike the window font
/// scale it replaces (obsolete in Dear ImGui 1.92), the size is a stack:
/// child windows begun inside it, and cards, inherit it rather than
/// starting again at the full 2x.
void kaiwaPushFontScale(float factor);

/// A section heading: label in ink, hairline rule beneath in `line`.
///
/// Drawn a quarter larger than the body copy around it.
void kaiwaSectionHeader(const char *label);

/// The one emphasised action on a screen. Gold fill, ink label.
///
/// For all three buttons `size.x` is a MINIMUM: a label longer than it
/// widens the button instead of being cut off (spec 024, FR-009). The
/// widths in this codebase were chosen for English, and a translation is
/// routinely a third longer. 0 still means "fit the label"; a negative
/// width still means "fill the space", and is the one case that can clip.
bool kaiwaPrimaryButton(const char *label, const ImVec2 &size = ImVec2(0, 0));

/// Everything else. Reads as a control without competing with the primary.
bool kaiwaSecondaryButton(const char *label, const ImVec2 &size = ImVec2(0, 0));

/// A plain ImGui button with the same minimum-width rule, for the places
/// that used ImGui::Button with a fixed size.
bool kaiwaButton(const char *label, const ImVec2 &size = ImVec2(0, 0));

/// A speaker, drawn: the size of an ImGui::SmallButton, with no text. @p id
/// is an ID only ("###..."); what it does belongs in the item's tooltip.
bool kaiwaSpeakerButton(const char *id);

/// The width kaiwaSpeakerButton takes, for laying out a row before drawing.
float kaiwaSpeakerButtonWidth();

#ifdef KAIWA_UI_TESTS
/// A button one of the three above drew narrower than its label - only
/// possible with a negative (fill) width in too small a space. The UI
/// test host's pseudo-language pass reads these (spec 024, FR-015).
struct KaiwaClippedLabel
{
    std::string window;
    std::string label;
    float labelWidth = 0.0f;
    float width = 0.0f;
};

/// The clipped buttons since the last call, and forgets them.
std::vector<KaiwaClippedLabel> kaiwaTakeClippedLabels();
#endif

/// Begin a raised card. Pairs with kaiwaEndCard(). Returns what BeginChild
/// returns, and must be closed either way - same contract as BeginChild.
///
/// Leave `size.y` at 0 and the card sizes itself to its contents, which is
/// almost always what you want: a fixed height is a number that has to be
/// re-guessed every time the text inside changes, and when it is wrong the
/// card clips its own content behind a scrollbar. Give a height only for a
/// deliberately scrolling list.
///
/// The card's text is the size around it: a child window inherits the font
/// size in force (kaiwaPushFontScale).
bool kaiwaBeginCard(const char *id, const ImVec2 &size = ImVec2(0, 0));
void kaiwaEndCard();
