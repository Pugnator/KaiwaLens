#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cfloat>
#include <unordered_set>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <glfw/glfw3native.h>
#include "kaiwa_app.hpp"
#include "kaiwa_theme.hpp"
#include "kaiwa_snippet.hpp"
#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hpp"
#endif
#include "furigana_layout.hpp"
#include "nihongo/furigana.hpp"
#include "word_card_model.hpp"
#include "speech.hpp"
#include <nihongo/voice_setup.hpp>
#include "kanji_stroke_widget.hpp"
#include "nihongo/grammar/constructions.hpp"
#include "nihongo/grammar/word_analyzer.hpp"
#include "nihongo/pitch_accent.hpp"
#include "lookup_log.hpp"
#include "nihongo/unicode_convert.hpp"
#include <dict_search.hpp>

#include "metrics/profiler.hpp"

namespace
{

/// KANJIDIC facts for one character of the current word (#338): shown in
/// the Kanji tab and in the headline hover tooltip. Built once per word
/// under lockSearch and cached — both consumers redraw every frame.
struct KanjiCardRow
{
    uint32_t cp = 0;
    std::string kun;
    std::string on;
    std::string meanings;
    uint32_t strokes = 0;
};
static std::string s_kanjiRowsFor;
static std::vector<KanjiCardRow> s_kanjiRows;

/// Rebuild s_kanjiRows for @p snippet if stale: every distinct kanji of the
/// scanned surface and of the matched entries' spellings, with its KANJIDIC
/// facts. Callers gate on hasWordInfo so a mid-lookup frame cannot pin an
/// empty cache under the final key.
static void ensureKanjiRows(const std::string &snippet, const SnippetInfo &info)
{
    if (s_kanjiRowsFor == snippet)
    {
        return;
    }
    s_kanjiRowsFor = snippet;
    s_kanjiRows.clear();

    std::unordered_set<uint32_t> seenCp;
    std::vector<uint32_t> orderedCps;
    const auto collect = [&](const std::string &text)
    {
        for (const char32_t cp32 : UnicodeConvert::detail::utf8ToUtf32(text))
        {
            const auto cp = static_cast<uint32_t>(cp32);
            if (cp >= 0x4E00 && seenCp.insert(cp).second)
            {
                orderedCps.push_back(cp);
            }
        }
    };
    collect(snippet); // the headline itself first — tooltip order follows it
    for (const auto &wordInfo : info.getWords())
    {
        for (const auto &kanjiForm : wordInfo.getKanji())
        {
            collect(kanjiForm);
        }
    }

    auto search = SnippetProcessor::get().lockSearch();
    for (const uint32_t cp : orderedCps)
    {
        KanjiCardRow row;
        row.cp = cp;
        if (search && search->kanjidict)
        {
            const uint32_t id = search->kanjidict->id_by_code_point(cp);
            if (id != 0)
            {
                row.strokes = search->kanjidict->stroke_number_by_id(id);
                for (const auto &k : search->kanjidict->kun_by_id(id))
                {
                    row.kun += row.kun.empty() ? k : ("  " + k);
                }
                for (const auto &o : search->kanjidict->on_by_id(id))
                {
                    row.on += row.on.empty() ? o : ("  " + o);
                }
                std::size_t shown = 0;
                for (const auto &m : search->kanjidict->meaning_by_id(id))
                {
                    if (shown++ == 5)
                    {
                        break;
                    }
                    row.meanings += row.meanings.empty() ? m : (", " + m);
                }
            }
        }
        s_kanjiRows.push_back(std::move(row));
    }
}

/** The hover explanation for the pitch line (field report, 2026-09-13).
 *
 *  "[0] heiban" is two pieces of notation and a Japanese word, sitting next
 *  to a line and a tick that are themselves notation. None of it says what
 *  it means, and a learner who does not already know cannot look it up from
 *  here. This says it — about this word, not in general: which mora the
 *  pitch falls after, what the shape is called, and what a particle after
 *  the word does, which is the part that is audible and the part that
 *  separates 平板 from 尾高.
 */
static void drawPitchTooltip(const std::vector<int> &accents, std::size_t moraCount)
{
    const int accent = accents.front();

    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 18.0f);
    ImGui::TextUnformatted("Pitch accent");
    ImGui::Separator();

    if (const auto cat = Nihongo::getPitchCategory(accent, moraCount))
    {
        ImGui::Text("%s %s", Nihongo::pitchCategoryJapanese(*cat), Nihongo::pitchCategoryName(*cat));
        ImGui::TextWrapped("%s", Nihongo::pitchCategoryDescription(*cat));
        ImGui::Spacing();
    }

    if (accent == 0)
    {
        ImGui::TextWrapped("[0] means there is no downstep: the pitch never falls inside the word.");
    }
    else
    {
        ImGui::TextWrapped("[%d] means the pitch falls after mora %d.", accent, accent);
    }
    ImGui::TextWrapped("The line runs over the high morae, and the tick is where the pitch drops.");
    ImGui::TextWrapped("%s", Nihongo::isFollowingParticleHigh(accent, moraCount)
                                 ? "A particle after the word (が, は) stays high."
                                 : "A particle after the word (が, は) is low.");

    // One entry in six carries several accepted accents (pitch_accent.hpp).
    // The card draws the first; saying so is better than leaving the reader
    // to wonder why the other numbers have no line.
    if (accents.size() > 1)
    {
        ImGui::Spacing();
        ImGui::TextWrapped("UniDic accepts more than one accent for this word. The contour drawn is the first.");
    }

    ImGui::Spacing();
    ImGui::TextDisabled("Accent data from UniDic. A mora is a beat: きょ is one, きよ is two.");
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/** Draw @p kana with the Tokyo pitch contour for the first accent in
 *  @p accents: an overline above the high morae and a drop tick where the
 *  pitch falls (#341). After it, the accent number(s) and the shape name.
 *  Declines silently when the contour cannot describe this reading —
 *  drawing a wrong contour teaches something false (pitch_accent.hpp's own
 *  rule).
 */
static void drawPitchReading(const std::string &kana, const std::vector<int> &accents)
{
    const auto morae = Nihongo::getKanaMorae(kana);
    const auto pitches = Nihongo::getMoraPitches(accents.front(), morae.size());
    if (pitches.empty())
    {
        return;
    }

    // Grouped so the hover covers the whole notation — the kana under the
    // contour, the number and the shape name are one thing being explained,
    // and hunting for the three pixels of the drop tick is not an interface.
    ImGui::BeginGroup();

    ImDrawList *draw = ImGui::GetWindowDrawList();
    const ImVec2 pos = ImGui::GetCursorScreenPos();
    ImGui::TextUnformatted(kana.c_str());

    // Mora boundaries measured with the live font, same trick as the header
    // brackets: metrics from the renderer that just drew the text.
    const ImU32 colour = ImGui::GetColorU32(ImGuiCol_PlotHistogram);
    std::string prefix;
    float xPrev = pos.x;
    const float yTop = pos.y - 2.0f;
    for (std::size_t i = 0; i < morae.size(); ++i)
    {
        prefix += morae[i];
        const float xNext = pos.x + ImGui::CalcTextSize(prefix.c_str()).x;
        if (pitches[i] == Nihongo::MoraPitch::High)
        {
            draw->AddLine(ImVec2(xPrev, yTop), ImVec2(xNext, yTop), colour, 2.0f);
            // The drop tick: after the accented mora, and — for odaka — at
            // the word edge, where a following particle would fall.
            const bool drops =
                (i + 1 < pitches.size() && pitches[i + 1] == Nihongo::MoraPitch::Low) ||
                (i + 1 == pitches.size() && !Nihongo::isFollowingParticleHigh(accents.front(), morae.size()));
            if (drops)
            {
                draw->AddLine(ImVec2(xNext, yTop), ImVec2(xNext, yTop + 6.0f), colour, 2.0f);
            }
        }
        xPrev = xNext;
    }

    // [2] nakadaka — plus the alternates UniDic accepts, if any.
    std::string label = "[" + std::to_string(accents.front()) + "]";
    for (std::size_t i = 1; i < accents.size(); ++i)
    {
        label += " [" + std::to_string(accents[i]) + "]";
    }
    if (const auto cat = Nihongo::getPitchCategory(accents.front(), morae.size()))
    {
        label += "  ";
        label += Nihongo::pitchCategoryName(*cat);
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", label.c_str());
    ImGui::EndGroup();

    if (ImGui::IsItemHovered())
    {
        drawPitchTooltip(accents, morae.size());
    }
}

/// Draw one word as ruby over its base text (#289 §3).
///
/// The layout arithmetic lives in furigana_layout.cc and is unit-tested; this
/// is only the ImGui half — measure, reserve the space, and blit two lines.
/// Reserving with Dummy() is what keeps the surrounding layout honest: without
/// it ImGui would not know the run occupies two lines and the next widget
/// would overlap the ruby.
void drawFuriganaSegments(const std::vector<Nihongo::FuriganaSegment> &segments)
{
    if (segments.empty())
    {
        return;
    }

    constexpr float kRubyScale = 0.5f;
    constexpr float kLineGap = 1.0f;

    const float baseHeight = ImGui::GetTextLineHeight();
    const auto measure = [](const std::string &text, float scale) -> float
    { return ImGui::CalcTextSize(text.c_str()).x * scale; };

    const auto layout = KaiwaUI::layoutFurigana(segments, measure, kRubyScale, kLineGap, baseHeight);
    if (layout.segments.empty())
    {
        return;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const ImU32 baseColour = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 rubyColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);

    const float rubyY = origin.y;
    const float baseY = origin.y + baseHeight * kRubyScale + kLineGap;

    for (const auto &segment : layout.segments)
    {
        if (!segment.ruby.empty())
        {
            draw->AddText(font, fontSize * kRubyScale, ImVec2(origin.x + segment.rubyX, rubyY), rubyColour,
                          segment.ruby.c_str());
        }
        draw->AddText(font, fontSize, ImVec2(origin.x + segment.baseX, baseY), baseColour, segment.base.c_str());
    }

    ImGui::Dummy(ImVec2(layout.width, layout.height));
}

/// Ruby for the dictionary form: 食べる over たべる.
void drawFuriganaRun(const std::string &surface, const std::string &reading)
{
    drawFuriganaSegments(Nihongo::distributeFurigana(surface, reading));
}

/// Ruby for the form actually on screen (#289 §3). Which alignment applies is
/// decided in core (distributeFuriganaForDisplay) so it can be tested without
/// a window; this only draws the answer.
void drawFuriganaForSurface(const std::string &scanned, const std::string &dictionaryForm, const std::string &reading)
{
    drawFuriganaSegments(Nihongo::distributeFuriganaForDisplay(scanned, dictionaryForm, reading));
}
} // namespace

/* ── The Japanese-voice popup (spec 022, US5) ────────────────────────────
 *
 * Windows keeps voices in two stores and they hold different sets, so this
 * has three answers rather than two: installed and reachable, installed but
 * invisible to us, or absent. The wording and the choice of action belong to
 * the SpeechVoice Lua module; this only draws them and reports what came
 * back.
 *
 * What it deliberately does NOT do is claim success. Both actions raise a
 * Windows administrator prompt and then run in a process this one cannot
 * watch, so the message after pressing promises a prompt and a restart, not
 * a finished installation.
 */
static Kaiwa::Speech::VoiceSetup s_voiceSetup;
static std::string s_voiceSetupResult;

static void drawVoiceSetupPopup()
{
    RECORD_CALL();
    // Sized from the viewport it is inside, not from the font. The Lookup
    // window is 600 px wide and the first version wrapped its text at 24
    // font-heights - over 800 px with the 2x atlas - so the message and the
    // second button ran off the right edge (field report, 2026-09-06).
    const ImGuiViewport *viewport = ImGui::GetMainViewport();
    const float margin = 24.0f;
    const float maxW = (std::max)(240.0f, viewport->WorkSize.x - margin * 2.0f);
    const float maxH = (std::max)(160.0f, viewport->WorkSize.y - margin * 2.0f);
    ImGui::SetNextWindowPos(
        ImVec2(viewport->WorkPos.x + viewport->WorkSize.x * 0.5f, viewport->WorkPos.y + viewport->WorkSize.y * 0.5f),
        ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
    ImGui::SetNextWindowSizeConstraints(ImVec2((std::min)(360.0f, maxW), 0.0f), ImVec2(maxW, maxH));

    if (!ImGui::BeginPopupModal("Japanese voice", nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    // Wrap at the popup's own edge, whatever width it ended up with.
    ImGui::PushTextWrapPos(0.0f);
    ImGui::TextUnformatted(s_voiceSetup.message.c_str());
    if (!s_voiceSetupResult.empty())
    {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextUnformatted(s_voiceSetupResult.c_str());
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    // The buttons share a row when they fit and stack when they do not: a
    // narrow window must never push one of them out of reach.
    const bool offerAction = s_voiceSetup.actionable() && s_voiceSetupResult.empty();
    const char *labels[3] = {offerAction ? s_voiceSetup.actionLabel.c_str() : nullptr, "Open Windows settings",
                             "Close"};
    const ImGuiStyle &style = ImGui::GetStyle();
    float rowWidth = 0.0f;
    int count = 0;
    for (const char *label : labels)
    {
        if (label != nullptr)
        {
            rowWidth += ImGui::CalcTextSize(label).x + style.FramePadding.x * 2.0f;
            ++count;
        }
    }
    rowWidth += style.ItemSpacing.x * static_cast<float>((std::max)(0, count - 1));
    const bool oneRow = rowWidth <= ImGui::GetContentRegionAvail().x;
    const float stackedWidth = oneRow ? 0.0f : ImGui::GetContentRegionAvail().x;

    bool first = true;
    const auto place = [&]
    {
        if (oneRow && !first)
        {
            ImGui::SameLine();
        }
        first = false;
    };

    if (offerAction)
    {
        place();
        if (ImGui::Button(s_voiceSetup.actionLabel.c_str(), ImVec2(stackedWidth, 0.0f)))
        {
            // Blocks while the administrator prompt is up, which is the one
            // moment the user is not looking at this window anyway.
            s_voiceSetupResult = Kaiwa::Speech::runJapaneseVoiceSetup();
            s_voiceSetup = Kaiwa::Speech::japaneseVoiceSetup();
        }
    }
    place();
    if (ImGui::Button("Open Windows settings", ImVec2(stackedWidth, 0.0f)))
    {
        // The route for someone who would rather not hand us a UAC prompt.
        Kaiwa::Speech::openLanguageSettings();
    }
    place();
    if (ImGui::Button("Close", ImVec2(stackedWidth, 0.0f)))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

namespace
{
/// The card's host window, in the only units it has: screen pixels.
constexpr int kCardHostW = 600;
constexpr int kCardHostH = 399;

/// Where the card appears: beside the captured region, never over it.
///
/// UI-OCR-005 - a lookup SHOULD NOT hide the line it came from. When the OCR
/// region is known, the card goes on whichever side of it has more room;
/// otherwise it opens at the cursor, which is where the reader is looking.
///
/// SCREEN coordinates, and that is the whole point. This decision used to be
/// made about the ImGui window INSIDE the host, against the host's own
/// 600x399 client area - while `region` is, and has to be, a position on the
/// display: ocr_overlay_window.cc adds it to each box and hands the sum
/// straight to CreateWindow. Comparing the two spaces put a capture 300px
/// down the display 300px down a 399px-tall window, so the card drew its
/// title bar at the bottom edge and everything under it off the end. The
/// clamps hid how wrong it was without making it right: with a 560px card in
/// a 600px window they collapse to "the left edge", which is why the card
/// looked stuck as well as low.
///
/// Placing the host is also the only version of this that can honour
/// UI-OCR-005 at all. The host is the card's presence on the display; the
/// ImGui window inside it cannot move out of its way.
ImVec2 wordCardHostPos(int cardW, int cardH)
{
    const float margin = 24.0f;

    int workX = 0, workY = 0, workW = 0, workH = 0;
    glfwGetMonitorWorkarea(getMonitorAtCursor(), &workX, &workY, &workW, &workH);

    double cursorX = 0.0, cursorY = 0.0;
    getGlobalMousePosX(overlayWindow, &cursorX, &cursorY);
    float left = static_cast<float>(cursorX);
    float top = static_cast<float>(cursorY);

#ifdef KAIWA_HAS_PADDLEOCR
    const auto region = Kaiwa::OCR::OCRManager::get().lastCaptureRegion();
    if (region.w > 0.0 && region.h > 0.0)
    {
        const float regionLeft = static_cast<float>(region.x);
        const float regionRight = static_cast<float>(region.x + region.w);
        const float roomLeft = regionLeft - static_cast<float>(workX);
        const float roomRight = static_cast<float>(workX + workW) - regionRight;
        left = (roomLeft > roomRight) ? (regionLeft - static_cast<float>(cardW) - margin) : (regionRight + margin);
        top = static_cast<float>(region.y);
    }
#endif

    // The work area has the last word, so the card never opens half off the
    // display or under the taskbar - which the cursor path could do on its
    // own, from a click near any edge.
    left = (std::max)(static_cast<float>(workX), (std::min)(left, static_cast<float>(workX + workW - cardW)));
    top = (std::max)(static_cast<float>(workY), (std::min)(top, static_cast<float>(workY + workH - cardH)));
    return ImVec2(left, top);
}

/// Where the card sits inside its host: centred, in VIEWPORT coordinates.
///
/// The host is already the size of the card plus a little, and it has
/// already been put where the reader needs it, so there is nothing left for
/// this to decide. Centring is what is left over, and it is the one answer
/// that cannot put an edge of the card past an edge of the window.
ImVec2 wordCardViewportPos(const ImGuiViewport *vp, ImVec2 hostSize, ImVec2 cardSize)
{
    const float left = vp->WorkPos.x + (std::max)(0.0f, (hostSize.x - cardSize.x) * 0.5f);
    const float top = vp->WorkPos.y + (std::max)(0.0f, (hostSize.y - cardSize.y) * 0.5f);
    return ImVec2(left, top);
}

/// How big the host actually is this frame, which is not always what ImGui
/// has been told.
///
/// overlayWindow is shared: it is the full-screen capture overlay before it
/// is the card's host. glfwSetWindowSize has just shrunk it to 600x399, but
/// on the frame the card first appears ImGui's display size can still be the
/// screen's - and that is the one frame ImGuiCond_Appearing acts on. Centring
/// a 560px card in a stale 2048px viewport asks for x=744, which ImGui then
/// clamps to the far corner to keep a sliver of title bar visible. That is
/// how the card came back at Pos=581,380 inside a 600x399 window even after
/// the coordinate-space fix, and imgui.ini is where it was caught.
///
/// The smaller of the two is right both ways round: a stale size is always
/// the larger one, and a display genuinely narrower than the card still wins.
ImVec2 wordCardHostSize(const ImGuiViewport *vp)
{
    return ImVec2((std::min)(static_cast<float>(kCardHostW), vp->WorkSize.x),
                  (std::min)(static_cast<float>(kCardHostH), vp->WorkSize.y));
}
} // namespace

void drawKaiwa_wordInfoWindow()
{
    RECORD_CALL();
    auto &snippetProcessor = SnippetProcessor::get();
    std::string snippet = snippetProcessor.getNextWordSnippet();
    bool isLoading = snippetProcessor.isLoading();
    if (snippet.empty() && !isLoading)
    {
        return;
    }

    static std::string lastSnippet = snippet;
    static double lastWindowX = 0;
    static double lastWindowY = 0;

    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_FALSE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_FALSE);

    // The word info window must always accept mouse input so users can
    // interact with the dictionary search. Previous code only cleared the
    // pass-through attribute when transitioning from a hidden state, which
    // left the window click-through whenever it was already visible (e.g.,
    // coming from the OCR overlay where pass-through is enabled).
    if (glfwGetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH) == GLFW_TRUE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    }

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwRestoreWindow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    // Ensure the word info overlay stays above OCR popup windows
    {
        HWND hwnd = glfwGetWin32Window(overlayWindow);
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }

    if ((lastWindowX == 0 && lastWindowY == 0) || lastSnippet != snippet)
    {
        const ImVec2 pos = wordCardHostPos(kCardHostW, kCardHostH);
        glfwSetWindowPos(overlayWindow, static_cast<int>(pos.x), static_cast<int>(pos.y));
        lastWindowX = pos.x;
        lastWindowY = pos.y;
    }

    glfwSetWindowSize(overlayWindow, kCardHostW, kCardHostH);
    glfwSetWindowOpacity(overlayWindow, 1.0f);

    // Skip frame if framebuffer is in a transient invalid state
    int fbW = 0, fbH = 0;
    {
        int wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    kaiwaClearToGround();

    // A TRANSIENT card, which is not a judgement call: UI-ARCH-001 is a MUST
    // and names this surface - "Lookup, capture and settings surfaces MUST
    // behave as transient". This was the entire viewport, which is sovereign
    // behaviour, and that single fact caused both complaints in #385. It
    // could not be moved because it WAS the screen, and it covered the line
    // it was opened from, which UI-OCR-005 names exactly.
    //
    // The posture was recorded as an open question on the grounds that
    // making it movable and resizable pulls it toward sovereign. It does
    // not. Cooper's transient posture is about coming and going and being
    // generously labelled; nothing in it says a window must be nailed down,
    // and transient utilities are movable as a matter of course.
    //
    // Keeping out of the way of the captured line, though, is the HOST
    // window's job and not this one's - see wordCardHostPos. What #385 left
    // behind was an ImGui window positioned on the display's terms inside a
    // host that is 600x399, which is how the card ended up drawn off its own
    // bottom edge.
    //
    // Saved settings are ON, and the incident in the old comment here is the
    // reason to keep the ### id: the card once shared the window name
    // "KaiwaLens" with the full-screen overlay and inherited its persisted
    // 2560x1415. It has its own id now, the constraints below clamp anything
    // a stale imgui.ini could restore, and the position is re-stated every
    // time the card appears rather than read back from settings.
    const ImGuiViewport *cardViewport = ImGui::GetMainViewport();
    const ImVec2 hostSize = wordCardHostSize(cardViewport);
    const float cardMaxW = (std::min)(780.0f, (std::max)(360.0f, hostSize.x - 32.0f));
    const float cardMaxH = (std::max)(240.0f, hostSize.y - 32.0f);
    const ImVec2 cardSize((std::min)(560.0f, cardMaxW), (std::min)(560.0f, cardMaxH));

    // UI-LAY-004: a floor and a ceiling, both stated.
    ImGui::SetNextWindowSizeConstraints(ImVec2(360.0f, 240.0f), ImVec2(cardMaxW, cardMaxH));
    ImGui::SetNextWindowSize(cardSize, ImGuiCond_FirstUseEver);

    // Appearing, not FirstUseEver. The card is transient - it comes back on
    // every lookup - so "where it opens" is a question with a fresh answer
    // each time, and the answer is centred on the host that wordCardHostPos
    // has just placed beside the captured line. It stays draggable within
    // the session it is open.
    //
    // FirstUseEver would also mean a stale imgui.ini outlives the fix: the
    // position this replaces was written to settings by every run that had
    // the bug, and would be restored over a corrected default forever.
    ImGui::SetNextWindowPos(wordCardViewportPos(cardViewport, hostSize, cardSize), ImGuiCond_Appearing);

    // A title bar, because the drag handle IS the affordance that says this
    // can be moved (UI-GLOBAL-006 wants something perceivable, not hover).
    // The ### keeps the settings key stable whatever the title says.
    const ImGuiWindowFlags kInnerFlags = ImGuiWindowFlags_NoCollapse;

    ImGui::Begin("Word lookup###KaiwaLensWordInfo", nullptr, kInnerFlags);

    // 食べる
    // What to display:
    // 1. The word info (kanji, reading, meaning)
    // 2. The snippet (the text that was selected)
    const auto infoPtr = snippetProcessor.snapshot(); // shared_ptr copy, no deep copy
    const SnippetInfo &info = *infoPtr;
    const bool hasWordInfo = info.ok && !info.getWords().empty();

    // The header goes in a child that auto-sizes but never takes more than
    // 55% of the card, so the tab strip below it is always on screen. The
    // tabs existed before #385 and gave no sign of it: they sat past the
    // bottom of a full-screen window, and UI-MOUSE-003 and AP-13 both say
    // scroll-to-discover is not discovery. A long header now scrolls inside
    // its own region instead of pushing the tabs out of the world.
    // An EXPLICIT height, not ImGuiChildFlags_AutoResizeY.
    //
    // AutoResizeY with a zero minimum is a trap, and it shipped one: imgui.h
    // says "it won't update its auto-size while clipped", so a child allowed
    // to measure to zero becomes fully clipped, stops measuring, and stays
    // at zero. The card rendered as an empty box - window and child painting
    // near-identical creams, no content, no way out of the state.
    //
    // A fixed split cannot do that. The header takes 58% and scrolls if it
    // needs to; the rest belongs to the tab strip and whichever tab is open.
    // The split is a proportion rather than a pixel count, so it still holds
    // if the host window's size ever stops being 600x399.
    const float headerHeight = (std::max)(72.0f, ImGui::GetContentRegionAvail().y * 0.58f);
    ImGui::BeginChild("##card_header", ImVec2(0.0f, headerHeight));

    auto computeSingleLineWidth = [](const std::string &text)
    {
        const ImGuiStyle &style = ImGui::GetStyle();
        ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size());
        float width = textSize.x + style.FramePadding.x * 2.0f;
        float avail = ImGui::GetContentRegionAvail().x;
        if (avail > 0.0f)
        {
            width = (std::min)(width, avail);
        }
        float minWidth = ImGui::GetFrameHeight() + style.FramePadding.x * 2.0f;
        width = (std::max)(width, minWidth);
        return width;
    };

    auto computeMultilineSize = [](const std::string &text)
    {
        const ImGuiStyle &style = ImGui::GetStyle();
        ImVec2 textSize = ImGui::CalcTextSize(text.c_str(), text.c_str() + text.size(), false, -1.0f);
        float avail = ImGui::GetContentRegionAvail().x;
        float width = textSize.x + style.FramePadding.x * 2.0f;
        if (avail > 0.0f)
        {
            width = (std::min)(width, avail);
        }
        float minWidth = ImGui::GetFrameHeight() * 3.0f;
        width = (std::max)(width, minWidth);
        float height = textSize.y + style.FramePadding.y * 2.0f;
        float minHeight = ImGui::GetTextLineHeightWithSpacing() * 2.0f;
        height = (std::max)(height, minHeight);
        return ImVec2(width, height);
    };

    // Card-wide state the tabs share: the Word tab's entry pager (#338 Q3
    // — one entry at a time, not 32 stacked) and the dictionary form's
    // parsed accent types. Reset together when the snippet changes.
    static int s_entryPage = 0;
    static std::vector<int> s_cardAccents;
    static Notes::LookupStats s_lookupStats;

    // ── The card, per the #338 mockup ──────────────────────────────────────
    // Header: the scanned word, large, with its grammar traced ON the word —
    // over-bracket on the stem, under-bracket labelling the construction —
    // and the reading of the form actually on screen beside it. Then the
    // dictionary form with its first gloss, then Word | Kanji | Examples
    // tabs. Span arithmetic lives in word_card_model.cc (unit-tested); this
    // function only measures pixels and draws lines.
    {
        // Construction matching is Lua-backed; per-frame would re-enter the
        // interpreter sixty times a second for an answer that only changes
        // with the snippet. Cached on the snippet text, like the strokes (#337).
        static std::string cachedFor;
        static KaiwaUI::WordCardModel cardModel;
        if (cachedFor != snippet || !hasWordInfo)
        {
            s_entryPage = 0; // a new word starts at its top-ranked entry
            std::string dictForm;
            std::string dictReading;
            std::string gloss;
            if (hasWordInfo)
            {
                const auto &top = info.getWords().front();
                dictForm = !top.getKanji().empty() ? top.getKanji().front()
                                                   : (!top.getReadings().empty() ? top.getReadings().front() : "");
                if (!top.getReadings().empty())
                {
                    dictReading = top.getReadings().front();
                }
                if (!top.getMeanings().empty())
                {
                    gloss = top.getMeanings().front();
                }
            }
            static Grammar::ConstructionFinder constructionFinder; // Lua-locked (#329)

            // ません is inflection, not a catalogue construction; its label
            // comes from the analyzer's own vocabulary ("polite negative").
            std::string inflectionLabel;
            if (hasWordInfo && snippet != dictForm)
            {
                try
                {
                    static Grammar::WordAnalyzer analyzer; // Lua-locked (#329)
                    const auto analysis = analyzer.analyze(snippet);
                    if (analysis.conjugation)
                    {
                        const auto &c = *analysis.conjugation;
                        if (c.formality == "polite")
                        {
                            inflectionLabel += "polite";
                        }
                        if (c.polarity == "negative")
                        {
                            inflectionLabel += inflectionLabel.empty() ? "negative" : " negative";
                        }
                        if (c.tense == "past")
                        {
                            inflectionLabel += inflectionLabel.empty() ? "past" : " past";
                        }
                        if (inflectionLabel.empty() && !c.form_type.empty() && c.form_type != "plain")
                        {
                            inflectionLabel = c.form_type;
                        }
                    }
                }
                catch (const std::exception &)
                {
                    // No analysis, no bracket — the header still stands.
                }
            }

            cardModel = KaiwaUI::buildWordCardModel(snippet, dictForm, dictReading, gloss,
                                                    constructionFinder.find(snippet), inflectionLabel);
            // Pitch accent for the dictionary form (#341): one query per new
            // word, only once the entry is in — while the lookup is still in
            // flight this block runs per frame and must not touch the lock.
            s_cardAccents.clear();
            if (hasWordInfo && !dictForm.empty())
            {
                auto search = SnippetProcessor::get().lockSearch();
                if (search && search->unidict)
                {
                    s_cardAccents = Nihongo::parseAccentTypes(search->unidict->accent_type_by_surface(dictForm));
                }
            }
            // The forget counter (#368): how many times this word has been
            // looked up. One indexed read per new word; the worker records
            // this very lookup just before the card publishes, so the count
            // shown includes today's meeting.
            if (hasWordInfo)
            {
                static Notes::LookupLog lookupLog;
                s_lookupStats = lookupLog.stats(snippet);
            }
            if (hasWordInfo)
            {
                cachedFor = snippet; // only pin the cache once the entry is in
            }
        }

        constexpr float kHeaderScale = 2.0f;
        const float labelSize = ImGui::GetFontSize() * 0.75f;
        ImDrawList *draw = ImGui::GetWindowDrawList();
        const ImU32 bracketColour = ImGui::GetColorU32(ImGuiCol_Text);
        const ImU32 labelColour = ImGui::GetColorU32(ImGuiCol_TextDisabled);

        // Room for the over-bracket above the headline.
        const bool hasStem = cardModel.stem.to > cardModel.stem.from;
        if (hasStem)
        {
            ImGui::Dummy(ImVec2(0.0f, 6.0f));
        }

        ImGui::SetWindowFontScale(kHeaderScale);
        const ImVec2 headPos = ImGui::GetCursorScreenPos();
        ImGui::TextUnformatted(cardModel.surface.c_str());
        const float headBottom = ImGui::GetItemRectMax().y;
        const bool headHovered = ImGui::IsItemHovered();

        // X position of a codepoint boundary, measured with the header font
        // still active so the metrics match what was just drawn.
        const auto xAt = [&](std::size_t cp)
        {
            const std::string prefix = KaiwaUI::cardUtf8Prefix(cardModel.surface, cp);
            return headPos.x + ImGui::CalcTextSize(prefix.c_str()).x;
        };

        // Which bracket the mouse is on. Resolved here, where the geometry
        // is, and drawn further down once the header font scale is back to
        // normal: a bracket and its one-word label are annotations like the
        // pitch mark, and were the only ones on the card that could not say
        // what they meant (field report, 2026-09-13).
        bool stemHovered = false;
        const KaiwaUI::CardSpan *hoveredSpan = nullptr;

        // Over-bracket on the stem.
        if (hasStem)
        {
            const float x1 = xAt(cardModel.stem.from) + 1.0f;
            const float x2 = xAt(cardModel.stem.to) - 1.0f;
            const float y = headPos.y - 3.0f;
            draw->AddLine(ImVec2(x1, y), ImVec2(x2, y), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x1, y), ImVec2(x1, y + 5.0f), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x2, y), ImVec2(x2, y + 5.0f), bracketColour, 1.5f);
            stemHovered = ImGui::IsMouseHoveringRect(ImVec2(x1, y - 4.0f), ImVec2(x2, y + 6.0f), false);
        }

        // Under-brackets with the construction name beneath.
        float labelBottom = headBottom;
        for (const auto &span : cardModel.constructions)
        {
            const float x1 = xAt(span.from) + 1.0f;
            const float x2 = xAt(span.to) - 1.0f;
            const float y = headBottom + 2.0f;
            draw->AddLine(ImVec2(x1, y), ImVec2(x2, y), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x1, y), ImVec2(x1, y - 5.0f), bracketColour, 1.5f);
            draw->AddLine(ImVec2(x2, y), ImVec2(x2, y - 5.0f), bracketColour, 1.5f);
            float spanBottom = y;
            if (!span.label.empty())
            {
                const ImVec2 textSize = ImGui::GetFont()->CalcTextSizeA(labelSize, FLT_MAX, 0.0f, span.label.c_str());
                draw->AddText(nullptr, labelSize, ImVec2((x1 + x2 - textSize.x) * 0.5f, y + 2.0f), labelColour,
                              span.label.c_str());
                spanBottom = y + 2.0f + textSize.y;
                labelBottom = (std::max)(labelBottom, spanBottom);
            }
            // The bracket and the label under it are one target: the label is
            // what the reader is reading, the bracket is what it points at.
            if (ImGui::IsMouseHoveringRect(ImVec2(x1, y - 6.0f), ImVec2(x2, spanBottom), false))
            {
                hoveredSpan = &span;
            }
        }
        // Which headline kanji the mouse is on — resolved while the header
        // metrics are still active, so the codepoint boundaries match the
        // pixels just drawn (#338: hover a kanji for its readings).
        uint32_t hoveredKanjiCp = 0;
        // A bracket wins over the character behind it: the stem's over-bracket
        // sits on top of the glyphs, and two tooltips in one frame stack on
        // top of each other.
        if (headHovered && hasWordInfo && !stemHovered && hoveredSpan == nullptr)
        {
            const float mouseX = ImGui::GetMousePos().x;
            const auto surface32 = UnicodeConvert::detail::utf8ToUtf32(cardModel.surface);
            for (std::size_t i = 0; i < surface32.size(); ++i)
            {
                if (surface32[i] >= 0x4E00 && mouseX >= xAt(i) && mouseX < xAt(i + 1))
                {
                    hoveredKanjiCp = static_cast<uint32_t>(surface32[i]);
                    break;
                }
            }
        }
        ImGui::SetWindowFontScale(1.0f);

        // No NewLine() here, and that is the point. TextUnformatted has
        // already ended the line; a NewLine() after it bought a whole blank
        // line of the UNSCALED font plus its spacing, on every card. At a
        // 42px font it put 50px between the word and its reading where 4px
        // is the spacing between any two lines - it read as a gap someone
        // had chosen, and it was reported as one.
        //
        // Nothing under the headline needed it. A plain noun has no stem
        // bracket and no construction label, and a conjugated one reserves
        // its own space below: with the NewLine gone, 食べた's reading still
        // clears its construction label by 9.5px, because that clearance
        // comes from the Dummy and never came from here.
        //
        // What DOES need clearing is the draw list's work. The brackets and
        // their labels are painted straight onto the window, so layout knows
        // nothing about them and the next widget would sit on top. That is
        // reserved below, and only when something was actually drawn.
        if (labelBottom > headBottom)
        {
            ImGui::Dummy(ImVec2(0.0f, labelBottom - headBottom + 2.0f));
        }

        // What the brackets mean, for whoever did not already know.
        if (stemHovered || hoveredSpan != nullptr)
        {
            ImGui::BeginTooltip();
            ImGui::PushTextWrapPos(ImGui::GetFontSize() * 18.0f);
            if (stemHovered)
            {
                ImGui::TextUnformatted("Stem");
                ImGui::TextWrapped("The part of the word that survives conjugation — the bracket marks how much of "
                                   "what is on screen is the word itself.");
                if (!cardModel.dictionaryForm.empty())
                {
                    ImGui::TextWrapped("Dictionary form: %s", cardModel.dictionaryForm.c_str());
                }
            }
            else
            {
                ImGui::TextUnformatted(hoveredSpan->label.c_str());
                ImGui::Separator();
                if (!hoveredSpan->fullName.empty())
                {
                    ImGui::TextWrapped("%s", hoveredSpan->fullName.c_str());
                }
                if (!hoveredSpan->meaning.empty())
                {
                    ImGui::TextWrapped("%s", hoveredSpan->meaning.c_str());
                }
                // The plain inflections carry no catalogue entry — they are
                // the deinflection engine's answer, not a construction — so
                // what they have to say is which form this is and what it
                // came from.
                if (hoveredSpan->fullName.empty() && hoveredSpan->meaning.empty())
                {
                    ImGui::TextWrapped("The ending the word carries here.");
                    if (!cardModel.dictionaryForm.empty())
                    {
                        ImGui::TextWrapped("Dictionary form: %s", cardModel.dictionaryForm.c_str());
                    }
                }
            }
            ImGui::PopTextWrapPos();
            ImGui::EndTooltip();
        }

        // Reading of the inflected form, on its own line BELOW the word —
        // beside it, a long word pushed the kana off the card (#338 review).
        if (!cardModel.inflectedReading.empty() && cardModel.inflectedReading != cardModel.surface)
        {
            ImGui::TextDisabled("%s", cardModel.inflectedReading.c_str());
            // Two kana lines can be identical (災害 → さいがい twice, once
            // here and once under the pitch contour). Saying which is which
            // is the difference between a duplicate and two facts.
            ImGui::SetItemTooltip("How the form on screen is read.");
        }

        // The hover card: the character with its KANJIDIC basics.
        if (hoveredKanjiCp != 0)
        {
            ensureKanjiRows(snippet, info);
            for (const auto &row : s_kanjiRows)
            {
                if (row.cp != hoveredKanjiCp)
                {
                    continue;
                }
                ImGui::BeginTooltip();
                ImGui::PushTextWrapPos(ImGui::GetFontSize() * 14.0f);
                if (!row.kun.empty())
                {
                    ImGui::TextUnformatted(row.kun.c_str());
                }
                if (!row.on.empty())
                {
                    ImGui::TextDisabled("%s", row.on.c_str());
                }
                if (!row.meanings.empty())
                {
                    ImGui::TextWrapped("%s", row.meanings.c_str());
                }
                if (row.strokes > 0)
                {
                    ImGui::TextDisabled("%u strokes", row.strokes);
                }
                if (row.kun.empty() && row.on.empty() && row.meanings.empty())
                {
                    ImGui::TextDisabled("No KANJIDIC entry.");
                }
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
                break;
            }
        }

        if (isLoading)
        {
            ImGui::TextDisabled("Looking up...");
        }
        else if (!hasWordInfo)
        {
            ImGui::TextDisabled("No dictionary entry found.");
        }
        else
        {
            // Dictionary form + gloss, compact.
            if (!cardModel.dictionaryForm.empty() && cardModel.dictionaryForm != cardModel.surface)
            {
                ImGui::Spacing();
                ImGui::SetWindowFontScale(1.2f);
                ImGui::TextUnformatted(cardModel.dictionaryForm.c_str());
                ImGui::SetWindowFontScale(1.0f);
                ImGui::SetItemTooltip("Dictionary form: how the word is listed, before the ending it has on screen.");
            }
            // Pitch accent on the dictionary reading (#338 Q2/#341): the
            // contour belongs to the lexeme, so it renders here and not on
            // the conjugated headline. Absent data (pre-#342 install, or a
            // word UniDic has no accent for) simply draws nothing.
            if (!s_cardAccents.empty() && !cardModel.dictionaryReading.empty())
            {
                drawPitchReading(cardModel.dictionaryReading, s_cardAccents);
            }
            if (!cardModel.gloss.empty())
            {
                ImGui::TextWrapped("%s", cardModel.gloss.c_str());
            }
            // "5th lookup since Aug 2" — every lookup after the first is a
            // moment the word was met and not remembered. Silent on a first
            // meeting; a counter of 1 would just be noise.
            if (s_lookupStats.count > 1)
            {
                char firstSeen[32] = "";
                std::tm tmv{};
#ifdef _WIN32
                localtime_s(&tmv, &s_lookupStats.firstSeen);
#else
                localtime_r(&s_lookupStats.firstSeen, &tmv);
#endif
                std::strftime(firstSeen, sizeof(firstSeen), "%b %d", &tmv);
                const int n = s_lookupStats.count;
                const char *suffix = (n % 100 / 10 == 1) ? "th"
                                     : (n % 10 == 1)     ? "st"
                                     : (n % 10 == 2)     ? "nd"
                                     : (n % 10 == 3)     ? "rd"
                                                         : "th";
                ImGui::TextDisabled("%d%s lookup since %s", n, suffix, firstSeen);
                ImGui::SetItemTooltip("How many times you have looked this word up, counting this one. It first "
                                      "appeared on %s. A word you keep meeting is a word worth learning.",
                                      firstSeen);
            }

            // ── Hear it (spec 022, US5) ──────────────────────────────────
            //
            // Windows' own synthesiser, not a recording. The audio dictionary
            // holds metadata for 6,332 of 248,888 sentences and no audio at
            // all - about 2.5%, and sentences rather than words - so a
            // recording is not an answer this feature could give. A voice can
            // say any word, and it costs no download and no network.
            //
            // The control is ABSENT rather than disabled when no Japanese
            // voice is installed - the common case, since a Japanese voice is
            // a Windows language-pack component - and the reason plus the fix
            // are one hover away.
            {
                // Read, never computed here. Asking SAPI costs COM apartment
                // setup and a walk of every installed voice; doing that inside
                // a frame froze the first card into a black window (field
                // report, 2026-09-06). Startup primes it off the UI thread.
                const auto voices = KaiwaUI::Speech::japaneseVoiceAvailability();
                const bool s_canSpeak = voices == KaiwaUI::Speech::VoiceAvailability::Present;
                const std::string &spoken =
                    cardModel.dictionaryForm.empty() ? cardModel.surface : cardModel.dictionaryForm;
                ImGui::Spacing();
                if (voices == KaiwaUI::Speech::VoiceAvailability::Unknown)
                {
                    // Not known yet. Saying nothing beats blocking to find out,
                    // and beats claiming an answer we do not have.
                }
                else if (s_canSpeak)
                {
                    if (ImGui::SmallButton("Hear it") && !spoken.empty())
                    {
                        KaiwaUI::Speech::speakJapanese(spoken);
                    }
                    ImGui::SameLine();
                    ImGui::TextDisabled("(%s)", KaiwaUI::Speech::synthesisedLabel());
                    if (ImGui::IsItemHovered())
                    {
                        ImGui::SetTooltip("Windows reads this aloud. It is a synthesiser, not a native recording.");
                    }
                }
                else
                {
                    // An explanation the reader cannot act on is where this
                    // used to stop: a tooltip saying "no Japanese voice" and
                    // nothing to press. The helper installs it (spec 022 US5,
                    // Lua module SpeechVoice).
                    if (ImGui::SmallButton("Hear it: set up a Japanese voice"))
                    {
                        s_voiceSetup = Kaiwa::Speech::japaneseVoiceSetup();
                        s_voiceSetupResult.clear();
                        ImGui::OpenPopup("Japanese voice");
                    }
                    drawVoiceSetupPopup();
                }
            }
        }
    }

    ImGui::EndChild(); // ##card_header

    ImGui::Spacing();

    if (hasWordInfo && ImGui::BeginTabBar("##card_tabs"))
    {
        if (ImGui::BeginTabItem("Word"))
        {
            // ONE entry at a time (#338 Q3): ranked direct-hit first (#337),
            // so page 1 is the entry the header summarised; the し-style
            // pile-up of 30 homophones becomes a pager instead of a wall.
            const auto &words = info.getWords();
            const int entryCount = static_cast<int>(words.size());
            if (s_entryPage >= entryCount)
            {
                s_entryPage = 0;
            }
            if (entryCount > 1)
            {
                if (ImGui::ArrowButton("##prev_entry", ImGuiDir_Left))
                {
                    s_entryPage = (s_entryPage + entryCount - 1) % entryCount;
                }
                ImGui::SameLine();
                ImGui::Text("Entry %d of %d", s_entryPage + 1, entryCount);
                ImGui::SameLine();
                if (ImGui::ArrowButton("##next_entry", ImGuiDir_Right))
                {
                    s_entryPage = (s_entryPage + 1) % entryCount;
                }
                ImGui::Separator();
            }

            const auto &wordInfo = words[static_cast<std::size_t>(s_entryPage)];
            const auto &kanjiForms = wordInfo.getKanji();
            std::unordered_set<std::string> seenReadings;
            std::string plainReadings;
            for (const auto &reading : wordInfo.getReadings())
            {
                if (!seenReadings.insert(reading).second)
                {
                    continue;
                }
                if (kanjiForms.empty())
                {
                    if (!plainReadings.empty())
                    {
                        plainReadings += "  ";
                    }
                    plainReadings += reading;
                    continue;
                }
                drawFuriganaForSurface(wordInfo.getSurface(), kanjiForms.front(), reading);
            }
            if (!plainReadings.empty())
            {
                ImGui::TextDisabled("%s", plainReadings.c_str());
            }
            ImGui::Separator();

            bool hasMeaning = false;
            std::unordered_set<std::string> seenMeanings;
            size_t meaningIndex = 0;
            for (const auto &meaning : wordInfo.getMeanings())
            {
                if (!seenMeanings.insert(meaning).second)
                {
                    continue;
                }
                hasMeaning = true;
                ImGui::PushID(static_cast<int>(meaningIndex++));
                ImVec2 size = computeMultilineSize(meaning);
                ImGui::InputTextMultiline("##Meaning", const_cast<char *>(meaning.c_str()), meaning.size() + 1, size,
                                          ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
                ImGui::PopID();
            }
            if (!hasMeaning)
            {
                ImGui::TextDisabled("No meaning entries available.");
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Kanji"))
        {
            // Stroke-order diagrams (#194) plus each character's KANJIDIC
            // facts (#338), from the shared per-word cache — the same rows
            // back the headline hover tooltip.
            ensureKanjiRows(snippet, info);

            bool anyDrawn = false;
            for (const auto &row : s_kanjiRows)
            {
                ImGui::PushID(static_cast<int>(row.cp));
                const bool drawn = KaiwaUI::drawKanjiStrokes(row.cp, 110.0f);
                anyDrawn |= drawn;
                const bool hasFacts = !row.kun.empty() || !row.on.empty() || !row.meanings.empty();
                if (hasFacts)
                {
                    if (drawn)
                    {
                        ImGui::SameLine();
                    }
                    ImGui::BeginGroup();
                    // Two kana lines, one plain and one grey, and nothing on
                    // the card ever said which was which.
                    if (!row.kun.empty())
                    {
                        ImGui::TextUnformatted(row.kun.c_str());
                        ImGui::SetItemTooltip(
                            "Kun reading: the native Japanese word written with this character, used when it "
                            "stands alone or with kana endings.");
                    }
                    if (!row.on.empty())
                    {
                        ImGui::TextDisabled("%s", row.on.c_str());
                        ImGui::SetItemTooltip("On reading: the reading borrowed from Chinese, used mostly in "
                                              "compounds of two or more kanji.");
                    }
                    if (!row.meanings.empty())
                    {
                        ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + ImGui::GetContentRegionAvail().x);
                        ImGui::TextWrapped("%s", row.meanings.c_str());
                        ImGui::PopTextWrapPos();
                    }
                    if (row.strokes > 0)
                    {
                        ImGui::TextDisabled("%u strokes", row.strokes);
                        ImGui::SetItemTooltip("Strokes in the character, in the order the diagram animates them.");
                    }
                    ImGui::EndGroup();
                    anyDrawn = true;
                }
                ImGui::Separator();
                ImGui::PopID();
            }
            if (!anyDrawn)
            {
                ImGui::TextDisabled("No stroke data for this word.");
            }
            ImGui::EndTabItem();
        }

        if (ImGui::BeginTabItem("Examples"))
        {
            bool hasExamples = false;
            bool needsSeparator = false;
            for (const auto &wordInfo : info.getWords())
            {
                const auto &examples = wordInfo.getExamples();
                if (examples.empty())
                {
                    continue;
                }
                hasExamples = true;
                if (info.getWords().size() > 1)
                {
                    if (needsSeparator)
                    {
                        ImGui::Separator();
                    }
                    ImGui::Text("Entry %u", wordInfo.getId());
                    needsSeparator = true;
                }
                ImGui::PushID(static_cast<int>(wordInfo.getId()));
                size_t exampleIndex = 0;
                for (const auto &example : examples)
                {
                    ImGui::PushID(static_cast<int>(exampleIndex++));
                    ImVec2 size = computeMultilineSize(example);
                    ImGui::InputTextMultiline("##Example", const_cast<char *>(example.c_str()), example.size() + 1,
                                              ImVec2(size.x, ImGui::GetTextLineHeightWithSpacing() * 4.0f),
                                              ImGuiInputTextFlags_ReadOnly | ImGuiInputTextFlags_NoHorizontalScroll);
                    ImGui::Spacing();
                    ImGui::PopID();
                }
                ImGui::PopID();
            }
            if (!hasExamples)
            {
                // The examples pass runs in the background after the fast card.
                ImGui::TextDisabled("No examples yet.");
            }
            ImGui::EndTabItem();
        }

        ImGui::EndTabBar();
    }

    ImGui::End();

    kaiwaClearToGround();
    lastSnippet = snippet;
}