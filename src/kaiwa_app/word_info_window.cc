#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "imgui_internal.h" // SetKeyOwner: the card owns Space
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <atomic>
#include <cfloat>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <optional>
#include <thread>
#include <unordered_set>
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/speech.hh"
#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "kaiwa_snippet.hh"
#ifdef KAIWA_HAS_PADDLEOCR
#include "ocr/ocr_manager.hh"
#endif
#include "nihongo/furigana.hh"
#include "word_card_model.hh"
#include "jtext/jtext_widget.hh"
#include "word_relationships.hh"
#include "flashcard_save.hh"
#include "speech.hh"
#include <nihongo/voice_setup.hh>
#include "kanji_stroke_widget.hh"
#include "nihongo/kanji_similarity.hh"
#include "card_body.hh"
#include "nihongo/grammar/conjugation_tables.hh"
#include "nihongo/grammar/parts_of_speech.hh"
#include "known_words.hh"
#include "kana_proc.hh"
#include "user_notes.hh"
#include "nihongo/sentence_search.hh"
#include "nihongo/unidic_search.hh"
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/pitch_accent.hh"
#include "lookup_log.hh"
#include "logger/log.hpp"
#include "nihongo/unicode_convert.hh"
#include <dict_search.hh>
#include "settings/manager.hh"
#include "ui_text.hh"

#include "metrics/profiler.hh"
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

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

/// Rebuild s_kanjiRows for @p snippet if stale: the kanji of what was
/// looked up or, for a word looked up in kana, of the one spelling the
/// card shows under it, each with its KANJIDIC facts. Callers gate on
/// hasWordInfo so a mid-lookup frame cannot pin an empty cache under the
/// final key.
static void ensureKanjiRows(const std::string &snippet, const SnippetInfo &info)
{
    if (s_kanjiRowsFor == snippet)
    {
        return;
    }
    s_kanjiRowsFor = snippet;
    s_kanjiRows.clear();

    // The spelling the card shows under the word: the top entry's first.
    const std::string shownSpelling = !info.getWords().empty() && !info.getWords().front().getKanji().empty()
                                          ? info.getWords().front().getKanji().front()
                                          : std::string();
    const std::vector<uint32_t> orderedCps = KaiwaUI::cardKanji(snippet, shownSpelling);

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

/// The card's state between frames, at file scope so the interface tests
/// can read it (spec 032 T041: stroke playback).
static KaiwaUI::Card::State &cardState()
{
    RECORD_CALL();
    static KaiwaUI::Card::State state;
    return state;
}

/// The word's two classes when its dictionaries disagree, per word (T050).
static Grammar::PartsOfSpeech::Comparison s_cardPartsOfSpeech;
/// The word's conjugation table and its entry, per word (T055).
static std::vector<KaiwaUI::Card::ConjugationRow> s_cardConjugation;
static uint32_t s_cardConjugationEntry = 0;
#ifdef KAIWA_UI_TESTS
/// The examples as the card last drew them: ordered, marked (T060, T061).
static std::vector<ExampleSentence> s_examplesForTests;
static std::vector<ExampleToken> s_exampleMarksForTests;
#endif

/// The learner's word list, as entry ids: read once, kept with the list
/// as the card changes it (spec 032 T062). User 0, as the word list's other
/// callers.
static std::set<uint32_t> &myWords()
{
    RECORD_CALL();
    static std::set<uint32_t> ids = []
    {
        const auto listed = Notes::notesGetUserWordNotesList(0);
        return std::set<uint32_t>(listed.begin(), listed.end());
    }();
    return ids;
}

/// The order SentenceSearch.rank gives each entry's examples (spec 032
/// T061), by entry id; computed again when the word, the known set or the
/// examples' words change.
static std::vector<std::size_t> exampleOrder(const std::vector<ExampleSentence> &examples)
{
    RECORD_CALL();
    std::vector<std::vector<Nihongo::SentenceSearch::Word>> sentences;
    std::vector<std::size_t> lengths;
    for (const auto &example : examples)
    {
        std::vector<Nihongo::SentenceSearch::Word> words;
        for (const auto &token : example.tokens)
        {
            words.push_back({token.lookup ? token.word : token.text, token.reading, token.lookup});
        }
        sentences.push_back(std::move(words));
        lengths.push_back(UnicodeConvert::detail::utf8ToUtf32(example.japanese).size());
    }
    return Nihongo::SentenceSearch::rank(sentences, lengths);
}

#ifdef KAIWA_UI_TESTS
const KaiwaUI::Card::State &cardStateForTests()
{
    return cardState();
}

const std::vector<KaiwaUI::Card::ConjugationRow> &cardConjugationForTests()
{
    return s_cardConjugation;
}

const std::vector<ExampleToken> &cardExampleMarksForTests()
{
    return s_exampleMarksForTests;
}

const std::vector<ExampleSentence> &cardExamplesForTests()
{
    return s_examplesForTests;
}

std::pair<std::string, std::string> cardPartsOfSpeechForTests()
{
    RECORD_CALL();
    if (s_cardPartsOfSpeech.agree)
    {
        return {};
    }
    return {s_cardPartsOfSpeech.jmdict, s_cardPartsOfSpeech.unidic};
}
#endif
/// What the last setup run did, as the token runJapaneseVoiceSetup()
/// returns; empty until one has run.
static std::string s_voiceSetupResult;

/// The state and the outcome arrive as tokens; these are their words
/// (spec 024, research R17 F11). Written out, not built from the token,
/// so the build check can see every key.
static const char *voiceStatusKey(const std::string &status)
{
    RECORD_CALL();
    if (status == "ready")
    {
        return ui::key("card.voice.status.ready");
    }
    if (status == "hidden")
    {
        return ui::key("card.voice.status.hidden");
    }
    if (status == "unknown")
    {
        return ui::key("card.voice.status.unknown");
    }
    // Linux and the Mac: what to install, not a button (spec 032 T017).
    if (status == "missing_linux")
    {
        return ui::key("card.voice.status.missing_linux");
    }
    if (status == "missing_linux_manual")
    {
        return ui::key("card.voice.status.missing_linux_manual");
    }
    if (status == "missing_macos")
    {
        return ui::key("card.voice.status.missing_macos");
    }
    return ui::key("card.voice.status.missing");
}

/// The voice check for the system this runs on: Windows' own stores, or
/// on Linux and the Mac the platform's answer and SpeechVoice's guidance
/// (spec 032 T017). Only facts are gathered here; voice.lua decides.
static Kaiwa::Speech::VoiceSetup voiceSetupForThisSystem()
{
    RECORD_CALL();
    const Kaiwa::Platform::System system = Kaiwa::Platform::session().system;
    if (system == Kaiwa::Platform::System::Windows)
    {
        return Kaiwa::Speech::japaneseVoiceSetup();
    }
    std::string osRelease;
    if (system == Kaiwa::Platform::System::Linux)
    {
        std::ifstream in("/etc/os-release");
        osRelease.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
    }
    return Kaiwa::Speech::platformVoiceSetup(system == Kaiwa::Platform::System::MacOS ? "macos" : "linux",
                                             Kaiwa::Platform::Speech::reason(), osRelease);
}

static const char *voiceActionLabel(const std::string &status)
{
    return status == "hidden" ? ui::label("card.voice.action.hidden") : ui::label("card.voice.action.missing");
}

static const char *voiceOutcomeKey(const std::string &outcome)
{
    RECORD_CALL();
    if (outcome == "ready")
    {
        return ui::key("card.voice.outcome.ready");
    }
    if (outcome == "unsupported")
    {
        return ui::key("card.voice.outcome.unsupported");
    }
    if (outcome == "refused")
    {
        return ui::key("card.voice.outcome.refused");
    }
    if (outcome == "pending_hidden")
    {
        return ui::key("card.voice.outcome.pending_hidden");
    }
    if (outcome == "pending_missing")
    {
        return ui::key("card.voice.outcome.pending_missing");
    }
    return ui::key("card.voice.outcome.failed");
}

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

    if (!ImGui::BeginPopupModal(ui::label("card.voice.title"), nullptr, ImGuiWindowFlags_AlwaysAutoResize))
    {
        return;
    }

    // Wrap at the popup's own edge, whatever width it ended up with.
    ImGui::PushTextWrapPos(0.0f);
    const std::string statusText = ui::fill(voiceStatusKey(s_voiceSetup.status),
                                            {{"packages", s_voiceSetup.guidance}, {"url", s_voiceSetup.guidance}});
    ImGui::TextUnformatted(statusText.c_str());
    if (!s_voiceSetupResult.empty())
    {
        ImGui::Spacing();
        ImGui::Separator();
        ImGui::Spacing();
        ImGui::TextUnformatted(ui::tr(voiceOutcomeKey(s_voiceSetupResult)));
    }
    ImGui::PopTextWrapPos();
    ImGui::Spacing();

    // The buttons share a row when they fit and stack when they do not: a
    // narrow window must never push one of them out of reach.
    const bool offerAction = s_voiceSetup.actionable() && s_voiceSetupResult.empty();
    // Windows' language settings exist only on Windows.
    const bool windows = Kaiwa::Platform::session().system == Kaiwa::Platform::System::Windows;
    const char *labels[3] = {offerAction ? voiceActionLabel(s_voiceSetup.status) : nullptr,
                             windows ? ui::label("card.voice.open_settings") : nullptr, ui::label("card.voice.close")};
    const ImGuiStyle &style = ImGui::GetStyle();
    float rowWidth = 0.0f;
    int count = 0;
    for (const char *label : labels)
    {
        if (label != nullptr)
        {
            rowWidth += ImGui::CalcTextSize(label, nullptr, true).x + style.FramePadding.x * 2.0f;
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
        if (ImGui::Button(voiceActionLabel(s_voiceSetup.status), ImVec2(stackedWidth, 0.0f)))
        {
            // Blocks while the administrator prompt is up, which is the one
            // moment the user is not looking at this window anyway.
            s_voiceSetupResult = Kaiwa::Speech::runJapaneseVoiceSetup();
            s_voiceSetup = voiceSetupForThisSystem();
        }
    }
    if (windows)
    {
        place();
        if (ImGui::Button(ui::label("card.voice.open_settings"), ImVec2(stackedWidth, 0.0f)))
        {
            // The route for someone who would rather not hand us a UAC prompt.
            Kaiwa::Speech::openLanguageSettings();
        }
    }
    place();
    if (ImGui::Button(ui::label("card.voice.close"), ImVec2(stackedWidth, 0.0f)))
    {
        ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
}

namespace
{
/// Default and minimum CLIENT sizes for the native lookup window.
///
/// The old 600x399 host was both fixed and shorter than the card it hosted.
/// That is why the resize grip in the screenshot belonged to an ImGui panel
/// which could only move inside the real window.  The native host owns size
/// now; these are only its first-use dimensions and its usable floor.
constexpr int kCardHostDefaultW = 680;
constexpr int kCardHostDefaultH = 560;
constexpr int kCardHostMinW = 520;
constexpr int kCardHostMinH = 360;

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
    int workX = 0, workY = 0, workW = 1280, workH = 720; // no monitor seen: a sleeping display
    if (GLFWmonitor *monitor = getMonitorAtCursor(); monitor != nullptr)
    {
        glfwGetMonitorWorkarea(monitor, &workX, &workY, &workW, &workH);
    }

    double cursorX = 0.0, cursorY = 0.0;
    getGlobalMousePosX(overlayWindow, &cursorX, &cursorY);
    float left = static_cast<float>(cursorX);
    float top = static_cast<float>(cursorY);

#ifdef KAIWA_HAS_PADDLEOCR
    const auto region = Kaiwa::OCR::OCRManager::get().lastCaptureRegion();
    if (region.w > 0.0 && region.h > 0.0)
    {
        const float margin = 24.0f;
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
    // drawKaiwa_wordInfoWindow is called only in Lookup mode.  A gap in frame
    // numbers therefore means the shared overlay has just entered this mode,
    // even when the user looks up the same spelling twice in a row.
    static int lastLookupFrame = -2;
    const int thisFrame = ImGui::GetFrameCount();
    const bool enteringLookup = thisFrame != lastLookupFrame + 1;
    lastLookupFrame = thisFrame;

    // Moving and resizing belong to the native window, not to a second
    // draggable window drawn inside it.  Apart from fixing the misleading
    // double-window behaviour, this gives the user the normal Windows frame,
    // resize borders, snap support and accessibility semantics.
    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);
    glfwSetWindowSizeLimits(overlayWindow, kCardHostMinW, kCardHostMinH, GLFW_DONT_CARE, GLFW_DONT_CARE);
    glfwSetWindowTitle(overlayWindow, ui::tr("card.window_title"));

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
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }

    // Ensure the word info overlay stays above OCR popup windows
    Kaiwa::Platform::Overlay::raise(overlayWindow);

    static int observedWidth = 0;
    static int observedHeight = 0;
    // Read only outside the UI-test build, which never saves.
    [[maybe_unused]] static bool sizeSavePending = false;
    // Frames left for the window manager to apply the size asked for. X11
    // applies it later, and until then the window reports the size it had
    // (the monitor-sized capture overlay's): that is not the user's resize.
    static int settleFrames = 0;
    if (enteringLookup)
    {
        auto &settings = Settings::SettingsManager::get();
        int workX = 0, workY = 0, workW = 1280, workH = 720; // no monitor seen: a sleeping display
        if (GLFWmonitor *monitor = getMonitorAtCursor(); monitor != nullptr)
        {
            glfwGetMonitorWorkarea(monitor, &workX, &workY, &workW, &workH);
        }
        const int width =
            (std::max)(kCardHostMinW, (std::min)(settings.getInt("ui.word_lookup.width", kCardHostDefaultW), workW));
        const int height =
            (std::max)(kCardHostMinH, (std::min)(settings.getInt("ui.word_lookup.height", kCardHostDefaultH), workH));
        glfwSetWindowSize(overlayWindow, width, height);
        const ImVec2 pos = wordCardHostPos(width, height);
        glfwSetWindowPos(overlayWindow, static_cast<int>(pos.x), static_cast<int>(pos.y));
        observedWidth = width;
        observedHeight = height;
        sizeSavePending = false;
        settleFrames = 30;
    }

    glfwSetWindowOpacity(overlayWindow, 1.0f);

    // Remember the user's native-window resize.  Windows normally pauses the
    // render loop during a non-client drag, so this runs once on release.  The
    // mouse check also coalesces platforms which continue rendering while the
    // border is being dragged, avoiding a settings-file write for every pixel.
    int liveWidth = 0, liveHeight = 0;
    glfwGetWindowSize(overlayWindow, &liveWidth, &liveHeight);
    const bool sized = liveWidth == observedWidth && liveHeight == observedHeight;
    if (settleFrames > 0)
    {
        // Until the asked-for size arrives (or the window manager is given
        // up on), whatever the window reports is taken as it is.
        settleFrames = sized ? 0 : settleFrames - 1;
        observedWidth = settleFrames == 0 && !sized ? liveWidth : observedWidth;
        observedHeight = settleFrames == 0 && !sized ? liveHeight : observedHeight;
    }
    else if (!sized && glfwGetWindowAttrib(overlayWindow, GLFW_MAXIMIZED) == GLFW_TRUE)
    {
        // A maximized card is not a size to open the next one at.
        observedWidth = liveWidth;
        observedHeight = liveHeight;
    }
    else if (!sized)
    {
        observedWidth = liveWidth;
        observedHeight = liveHeight;
        auto &settings = Settings::SettingsManager::get();
        settings.setInt("ui.word_lookup.width", liveWidth);
        settings.setInt("ui.word_lookup.height", liveHeight);
        sizeSavePending = true;
    }
#ifndef KAIWA_UI_TESTS
    if (sizeSavePending && !Kaiwa::Platform::Display::primaryButtonDown())
    {
        Settings::SettingsManager::get().save();
        sizeSavePending = false;
    }
#endif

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

    // The ImGui surface is content, not a second window.  Pinning it to the
    // viewport prevents it from being dragged partly outside the host (the
    // second screenshot) and makes every native resize available to layout.
    const ImGuiViewport *cardViewport = ImGui::GetMainViewport();
    ImGui::SetNextWindowPos(cardViewport->WorkPos, ImGuiCond_Always);
    ImGui::SetNextWindowSize(cardViewport->WorkSize, ImGuiCond_Always);
    const ImGuiWindowFlags kInnerFlags = ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                         ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings;

    ImGui::Begin(ui::label("card.title", "KaiwaLensWordInfo"), nullptr, kInnerFlags);

    // Space and Shift+Space step through the recognised words, each pinned
    // as a click pins it. The card owns Space while it is up, so keyboard
    // navigation does not also press whichever button it rests on. Not
    // while a text field is being typed in: that Space is a space.
    if (!ImGui::GetIO().WantTextInput)
    {
        const ImGuiID spaceOwner = ImGui::GetID("##card_steps_words");
        ImGui::SetKeyOwner(ImGuiKey_Space, spaceOwner);
        if (hasOcrPopups() && ImGui::IsKeyPressed(ImGuiKey_Space, ImGuiInputFlags_None, spaceOwner))
        {
            stepOcrWord(ImGui::GetIO().KeyShift ? -1 : 1);
        }
    }

    // What to display: gathered from the live lookup into the card's view,
    // and drawn by Card::drawBody (spec 031 T016), which the tour's pretend
    // card draws with too.
    const auto infoPtr = snippetProcessor.snapshot(); // shared_ptr copy, no deep copy
    const SnippetInfo &info = *infoPtr;
    const bool hasWordInfo = info.ok && !info.getWords().empty();

    KaiwaUI::Card::State &s_cardState = cardState();
    static std::vector<int> s_cardAccents;
    static Notes::LookupStats s_lookupStats;

    // Construction matching is Lua-backed; per-frame would re-enter the
    // interpreter sixty times a second for an answer that only changes with
    // the snippet. Cached on the snippet text, like the strokes (#337).
    static std::string cachedFor;
    static KaiwaUI::WordCardModel cardModel;
    const bool lookupSettled = hasWordInfo || (info.ok && !isLoading);
    if (cachedFor != snippet || !lookupSettled)
    {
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

        // ません is inflection, not a catalogue construction; its label comes
        // from the analyzer's own vocabulary ("polite negative").
        std::string inflectionLabel;
        static Grammar::WordAnalyzer analyzer; // Lua-locked (#329)
        std::optional<Grammar::WordAnalysisResult> analyzed;
        if (hasWordInfo && snippet != dictForm)
        {
            try
            {
                const auto &analysis = analyzed.emplace(analyzer.analyze(snippet));
                if (analysis.conjugation)
                {
                    const auto &c = *analysis.conjugation;
                    // Which grammar goes into the bracket, and in which order,
                    // is inflection/conjugation_tables.lua's (AGENTS.md). The
                    // key names the combination as one phrase, ordered as
                    // each language orders it (spec 024, research R17 F9);
                    // the card only translates it.
                    const auto label =
                        Grammar::ConjugationTables::cardLabel(c.tense, c.polarity, c.formality, c.form_type);
                    if (label.family == "combination")
                    {
                        inflectionLabel = ui::term("card.inflection.", label.key);
                    }
                    else if (label.family == "form")
                    {
                        inflectionLabel = ui::term("grammar.term.", label.key);
                    }
                }
            }
            catch (const std::exception &e)
            {
                // No analysis, no bracket - the header still stands.
                LOG_DEBUG("Word card: no inflection label for {}: {}\n", snippet, e.what());
            }
        }

        cardModel = KaiwaUI::buildWordCardModel(snippet, dictForm, dictReading, gloss, constructionFinder.find(snippet),
                                                inflectionLabel);
        // The conjugation table (spec 032 T055): the stored one of the entry
        // the analysis settled on, or of the card's first entry when the word
        // was looked up as written; the row that is the snippet is marked.
        s_cardConjugation.clear();
        s_cardConjugationEntry = 0;
        if (hasWordInfo)
        {
            try
            {
                std::vector<Grammar::ConjugationForm> table;
                std::string method;
                if (analyzed && analyzed->entry_id != 0)
                {
                    table = analyzed->conjugation_table;
                    s_cardConjugationEntry = analyzed->entry_id;
                    method = analyzed->conjugation ? analyzed->conjugation->method : std::string();
                }
                else
                {
                    s_cardConjugationEntry = info.getWords().front().getId();
                    table = analyzer.storedTable(s_cardConjugationEntry);
                }
                const int marked = Grammar::conjugationHighlight(table, snippet, method);
                for (std::size_t i = 0; i < table.size(); ++i)
                {
                    s_cardConjugation.push_back(
                        {table[i].form_label, table[i].conjugation, static_cast<int>(i) == marked});
                }
            }
            catch (const std::exception &e)
            {
                LOG_DEBUG("Word card: no conjugation table for {}: {}\n", snippet, e.what());
                s_cardConjugation.clear();
            }
        }
        // Pitch accent for the dictionary form (#341): one query per new word,
        // only once the entry is in - while the lookup is still in flight this
        // block runs per frame and must not touch the lock.
        s_cardAccents.clear();
        s_cardPartsOfSpeech = {};
        if (hasWordInfo && !dictForm.empty())
        {
            // The two dictionaries' classes (spec 032 T050): gathered under
            // the search lock, compared after it, in Lua.
            std::vector<std::string> jmdictPos;
            std::vector<Grammar::PartsOfSpeech::Morpheme> unidicRows;
            {
                auto search = SnippetProcessor::get().lockSearch();
                if (search && search->unidict)
                {
                    s_cardAccents =
                        Nihongo::parseAccentTypes(search->unidict->accent_type_by_surface(dictForm, dictReading));
                    for (const uint32_t id : search->unidict->lookup(dictForm))
                    {
                        const auto row = search->unidict->get_entry(id);
                        if (row.found)
                        {
                            unidicRows.push_back({row.pos1, row.conjugation_type, row.conjugation_form, row.lemma});
                        }
                    }
                }
                if (search && search->jmdict)
                {
                    jmdictPos = search->jmdict->pos_by_id(info.getWords().front().getId());
                }
            }
            s_cardPartsOfSpeech = Grammar::PartsOfSpeech::compare(jmdictPos, unidicRows);
        }
        // The forget counter (#368): how many times this word has been looked
        // up. One indexed read per new word; the worker records this very
        // lookup just before the card publishes, so the count shown includes
        // today's meeting.
        if (hasWordInfo)
        {
            static Notes::LookupLog lookupLog;
            s_lookupStats = lookupLog.stats(snippet);
            cachedFor = snippet; // only pin the cache once the entry is in
        }
        else if (info.ok && !isLoading)
        {
            // Finished with no entry (a construction on its own): pin it too,
            // or this block re-enters Lua every frame.
            cachedFor = snippet;
        }
    }

    KaiwaUI::Card::View view;
    view.snippet = snippet;
    view.loading = isLoading;
    view.hasEntry = hasWordInfo;
    view.header = cardModel;
    // The reading in letters, in the system chosen in Settings.
    if (const std::string mode = Settings::getRomanizationMode(); mode != "off" && !cardModel.dictionaryReading.empty())
    {
        view.romanizedReading = mode == "polivanov" ? KanaProc::toKiriji(cardModel.dictionaryReading)
                                                    : KanaProc::toRomaji(cardModel.dictionaryReading);
    }
    if (!s_cardPartsOfSpeech.agree)
    {
        view.posJmdict = s_cardPartsOfSpeech.jmdict;
        view.posUnidic = s_cardPartsOfSpeech.unidic;
    }
    view.conjugationEntry = s_cardConjugationEntry;
    view.conjugation = s_cardConjugation;
    view.accents = s_cardAccents;
    view.lookups = s_lookupStats.count;
    view.firstSeen = s_lookupStats.firstSeen;
    if (hasWordInfo)
    {
        for (const auto &wordInfo : info.getWords())
        {
            view.entries.push_back({wordInfo.getId(), wordInfo.getSurface(), wordInfo.getKanji(),
                                    wordInfo.getReadings(), wordInfo.getMeanings(), wordInfo.getExamples(),
                                    myWords().contains(wordInfo.getId())});
        }
        // i+1 first (spec 032 T061): each entry's fetched examples, in the
        // order SentenceSearch.rank gives them against the known words, once
        // the sentences are words.
        const auto &knownWords = Notes::KnownWords::shared();
        view.iPlusOne = Settings::SettingsManager::get().getBool("card.examples.i_plus_one", false);
        view.knownWordsEmpty = knownWords.empty();
        if (view.iPlusOne && s_cardState.page == KaiwaUI::Card::Page::Examples && !view.exampleWordsPending)
        {
            static std::string orderedFor;
            static uint64_t orderedKnown = 0;
            static std::map<uint32_t, std::vector<std::size_t>> orders;
            if (orderedFor != snippet || orderedKnown != knownWords.generation())
            {
                orders.clear();
                for (const auto &entry : view.entries)
                {
                    orders[entry.id] = exampleOrder(entry.examples);
                }
                orderedFor = snippet;
                orderedKnown = knownWords.generation();
            }
            for (auto &entry : view.entries)
            {
                const auto order = orders.find(entry.id);
                if (order == orders.end() || order->second.size() != entry.examples.size())
                {
                    continue;
                }
                std::vector<ExampleSentence> ordered;
                ordered.reserve(entry.examples.size());
                for (const std::size_t i : order->second)
                {
                    ordered.push_back(std::move(entry.examples[i]));
                }
                entry.examples = std::move(ordered);
            }
        }
        // Which example words the learner knows (spec 032 T060), asked each
        // frame the examples are open, so a word just added is known at once.
        if (s_cardState.page == KaiwaUI::Card::Page::Examples)
        {
#ifdef KAIWA_UI_TESTS
            s_exampleMarksForTests.clear();
            s_examplesForTests.clear();
#endif
            const auto &known = knownWords;
            for (auto &entry : view.entries)
            {
                for (auto &example : entry.examples)
                {
                    for (auto &token : example.tokens)
                    {
                        token.known = token.counted && (known.contains(token.word) ||
                                                        (!token.reading.empty() && known.contains(token.reading)));
                    }
#ifdef KAIWA_UI_TESTS
                    s_exampleMarksForTests.insert(s_exampleMarksForTests.end(), example.tokens.begin(),
                                                  example.tokens.end());
                    s_examplesForTests.push_back(example);
#endif
                }
            }
        }
        view.exampleWordsPending = info.exampleWordsPending();
        ensureKanjiRows(snippet, info);
        // The look-alike pool (spec 032 T046): read from the corpus once, on
        // a worker, the first time a card has kanji; until then no list.
        Nihongo::LookAlikes &lookAlikes = Nihongo::LookAlikes::shared();
        static std::atomic<bool> s_lookAlikesStarted{false};
        const bool lookAlikesReady = lookAlikes.loaded();
        if (!lookAlikesReady && !s_kanjiRows.empty() && !s_lookAlikesStarted.exchange(true))
        {
            std::thread([path = Settings::getMainDatabasePath()] { (void)Nihongo::LookAlikes::shared().load(path); })
                .detach();
        }
        for (const auto &row : s_kanjiRows)
        {
            view.kanji.push_back(
                {row.cp, row.kun, row.on, row.meanings, row.strokes, &KaiwaUI::kanjiStrokesFor(row.cp), {}});
            if (lookAlikesReady)
            {
                for (const auto &look : lookAlikes.find(row.cp))
                {
                    view.kanji.back().lookAlikes.push_back({look.codepoint, look.literal,
                                                            look.onlyInTarget.empty() ? "" : look.onlyInTarget.front(),
                                                            look.onlyInThis.empty() ? "" : look.onlyInThis.front(),
                                                            &KaiwaUI::kanjiStrokesFor(look.codepoint)});
                }
            }
        }
    }

    // The action row's live half (spec 022, US3): what Anki said, whether a
    // voice is installed. Asked only when the row is drawn, as before.
    const std::string &word = cardModel.dictionaryForm.empty() ? cardModel.surface : cardModel.dictionaryForm;
    static std::string s_actionsFor;
    static std::string s_saveMessage;
    static bool s_saved = false;
    // Hear it says it is speaking for a moment after it is pressed [H]:
    // the press is otherwise silent on screen until the voice starts.
    constexpr double kSpeakingSeconds = 1.5;
    static double s_speakingUntil = 0.0;
    view.speaking = ImGui::GetTime() < s_speakingUntil;
    KaiwaUI::Card::Sink sink;
    if (hasWordInfo && !isLoading)
    {
        if (s_actionsFor != snippet)
        {
            s_actionsFor = snippet;
            s_saveMessage.clear();
            s_saved = KaiwaUI::Flashcards::isSaved(word);
        }
        if (auto saved = KaiwaUI::Flashcards::takeResult(); saved && saved->word == word)
        {
            s_saveMessage = ui::fill(
                KaiwaUI::Flashcards::outcomeKey(saved->outcome),
                {{"word", saved->word}, {"deck", saved->deck}, {"model", saved->model}, {"error", saved->error}});
            s_saved = KaiwaUI::Flashcards::isInFlashcards(saved->outcome);
        }
        // Read, never computed here. Asking SAPI costs COM apartment setup
        // and a walk of every installed voice; doing that inside a frame
        // froze the first card into a black window (field report,
        // 2026-09-06). Startup primes it off the UI thread.
        const auto voices = KaiwaUI::Speech::japaneseVoiceAvailability();
        const auto &top = info.getWords().front();
        view.actions = KaiwaUI::cardActions(
            {top.getId(), cardModel.constructions.size(), voices == KaiwaUI::Speech::VoiceAvailability::Present});
        view.voices = voices == KaiwaUI::Speech::VoiceAvailability::Unknown   ? KaiwaUI::Card::Voices::Unknown
                      : voices == KaiwaUI::Speech::VoiceAvailability::Present ? KaiwaUI::Card::Voices::Present
                                                                              : KaiwaUI::Card::Voices::Absent;
        view.voiceLabel = KaiwaUI::Speech::synthesisedLabel();
        view.saving = KaiwaUI::Flashcards::saving();
        view.saved = s_saved;
        view.saveMessage = s_saveMessage;

        const uint32_t topId = top.getId();
        sink.save = [&word]
        {
            const std::string reading = !cardModel.dictionaryReading.empty() && cardModel.dictionaryReading != word
                                            ? cardModel.dictionaryReading
                                            : std::string();
            if (KaiwaUI::Flashcards::save({word, reading, cardModel.gloss}))
            {
                s_saveMessage.clear();
            }
        };
        sink.hear = [&word]
        {
            // The system's own synthesiser, not a recording (US5).
            if (!word.empty() && KaiwaUI::Speech::speakJapanese(word))
            {
                s_speakingUntil = ImGui::GetTime() + kSpeakingSeconds;
            }
        };
        sink.setupVoice = []
        {
            s_voiceSetup = voiceSetupForThisSystem();
            s_voiceSetupResult.clear();
            ImGui::OpenPopup(ui::label("card.voice.title"));
        };
        sink.voicePopup = [] { drawVoiceSetupPopup(); };
        sink.relationships = [topId, &word]
        {
            // One query per press, from the search layer (research R9).
            auto search = SnippetProcessor::get().lockSearch();
            return search ? KaiwaUI::relationshipsView(
                                KaiwaUI::gatherRelationships(*search, topId, cardModel.dictionaryReading, word))
                          : KaiwaUI::relationshipsView({});
        };
    }
    // A related word or an example's word: the card moves to it, as a lookup
    // of it, so the row and its panels reset.
    sink.openWord = [](const std::string &other) { SnippetProcessor::get().addSnippet(other); };
    sink.exampleWords = [] { SnippetProcessor::get().requestExampleWords(); };
    sink.myWords = [](uint32_t entryId, bool add)
    {
        const bool done = add ? Notes::notesAddWord(entryId, 0) : Notes::notesRmWord(entryId, 0);
        if (done)
        {
            if (add)
            {
                myWords().insert(entryId);
            }
            else
            {
                myWords().erase(entryId);
            }
            // The examples mark it known from the next frame.
            Notes::KnownWords::shared().refresh();
        }
    };
    sink.iPlusOneChanged = [](bool on)
    {
        Settings::SettingsManager::get().setBool("card.examples.i_plus_one", on);
#ifndef KAIWA_UI_TESTS
        Settings::SettingsManager::get().save();
#endif
    };

    KaiwaUI::Card::drawBody(view, s_cardState, sink);

    ImGui::End();

    kaiwaClearToGround();
}
