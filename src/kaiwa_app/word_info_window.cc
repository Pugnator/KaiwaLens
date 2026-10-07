#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "imgui_internal.h" // SetKeyOwner: the card owns Space
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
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
#include "card_details.hh"
#include "ui_tasks.hh"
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

/// The learner's word list, as entry ids: read once in the background,
/// kept with the list as the card changes it (spec 032 T062). User 0, as
/// the word list's other callers. UI-thread state; until the read answers,
/// no entry is marked as listed.
struct MyWords
{
    std::set<uint32_t> ids;
    bool asked = false;
};
static MyWords &myWords()
{
    RECORD_CALL();
    static MyWords words;
    return words;
}

void primeWordInfoWindow()
{
    RECORD_CALL();
    // Opening the user database took 200 ms, in the first card's frame.
    MyWords &words = myWords();
    if (words.asked)
    {
        return;
    }
    words.asked = true;
    KaiwaUI::Tasks::run(
        []
        {
            const auto listed = Notes::notesGetUserWordNotesList(0);
            KaiwaUI::Tasks::post([listed] { myWords().ids.insert(listed.begin(), listed.end()); });
        });
}

/// The order SentenceSearch.rank gives each entry's examples (spec 032
/// T061), by entry id. Lua: called in the background only.
static std::map<uint32_t, std::vector<std::size_t>>
exampleOrders(const std::vector<std::pair<uint32_t, std::vector<ExampleSentence>>> &entries)
{
    RECORD_CALL();
    std::map<uint32_t, std::vector<std::size_t>> orders;
    for (const auto &[id, examples] : entries)
    {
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
        orders[id] = Nihongo::SentenceSearch::rank(sentences, lengths);
    }
    return orders;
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
/// A setup run is out: it waits on an administrator prompt, in the
/// background, and the popup offers nothing more until it answers.
static bool s_voiceSetupRunning = false;
/// The voice check answered: open the popup where it is drawn.
static bool s_voicePopupWanted = false;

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
    const bool offerAction = s_voiceSetup.actionable() && s_voiceSetupResult.empty() && !s_voiceSetupRunning;
    // Windows' language settings exist only on Windows.
    const bool windows = Kaiwa::Platform::session().system == Kaiwa::Platform::System::Windows;
    const char *labels[3] = {offerAction ? voiceActionLabel(s_voiceSetup.status) : nullptr,
                             windows ? ui::label("card.voice.open_settings") : nullptr, ui::label("card.voice.close")};
    const ImGuiStyle &style = ImGui::GetStyle();
    float rowWidth = 0.0f;
    int32_t count = 0;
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
            // Waits while the administrator prompt is up: on the lane for
            // waiting on other programs, so the card's own work goes on.
            s_voiceSetupRunning = true;
            KaiwaUI::Tasks::run(
                []
                {
                    std::string result = Kaiwa::Speech::runJapaneseVoiceSetup();
                    Kaiwa::Speech::VoiceSetup setup = voiceSetupForThisSystem();
                    KaiwaUI::Tasks::post(
                        [result = std::move(result), setup = std::move(setup)]() mutable
                        {
                            s_voiceSetupResult = std::move(result);
                            s_voiceSetup = std::move(setup);
                            s_voiceSetupRunning = false;
                        });
                },
                KaiwaUI::Tasks::Lane::Network);
        }
    }
    if (windows)
    {
        place();
        if (ImGui::Button(ui::label("card.voice.open_settings"), ImVec2(stackedWidth, 0.0f)))
        {
            // The route for someone who would rather not hand us a UAC prompt.
            KaiwaUI::Tasks::run([] { Kaiwa::Speech::openLanguageSettings(); });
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
constexpr int32_t kCardHostDefaultW = 680;
constexpr int32_t kCardHostDefaultH = 560;
constexpr int32_t kCardHostMinW = 520;
constexpr int32_t kCardHostMinH = 360;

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
ImVec2 wordCardHostPos(int32_t cardW, int32_t cardH)
{
    int32_t workX = 0, workY = 0, workW = 1280, workH = 720; // no monitor seen: a sleeping display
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
    static int32_t lastLookupFrame = -2;
    const int32_t thisFrame = ImGui::GetFrameCount();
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

    static int32_t observedWidth = 0;
    static int32_t observedHeight = 0;
    // Read only outside the UI-test build, which never saves.
    [[maybe_unused]] static bool sizeSavePending = false;
    // Frames left for the window manager to apply the size asked for. X11
    // applies it later, and until then the window reports the size it had
    // (the monitor-sized capture overlay's): that is not the user's resize.
    static int32_t settleFrames = 0;
    if (enteringLookup)
    {
        auto &settings = Settings::SettingsManager::get();
        int32_t workX = 0, workY = 0, workW = 1280, workH = 720; // no monitor seen: a sleeping display
        if (GLFWmonitor *monitor = getMonitorAtCursor(); monitor != nullptr)
        {
            glfwGetMonitorWorkarea(monitor, &workX, &workY, &workW, &workH);
        }
        const int32_t width =
            (std::max)(kCardHostMinW, (std::min)(settings.getInt("ui.word_lookup.width", kCardHostDefaultW), workW));
        const int32_t height =
            (std::max)(kCardHostMinH, (std::min)(settings.getInt("ui.word_lookup.height", kCardHostDefaultH), workH));
        glfwSetWindowSize(overlayWindow, width, height);
        const ImVec2 pos = wordCardHostPos(width, height);
        glfwSetWindowPos(overlayWindow, static_cast<int32_t>(pos.x), static_cast<int32_t>(pos.y));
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
    int32_t liveWidth = 0, liveHeight = 0;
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
        KaiwaUI::Tasks::saveSettings();
        sizeSavePending = false;
    }
#endif

    // Skip frame if framebuffer is in a transient invalid state
    int32_t fbW = 0, fbH = 0;
    {
        int32_t wW = 0, wH = 0;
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
    static std::vector<int32_t> s_cardAccents;

    // The analysis, the conjugation table, the accent, the classes and the
    // kanji come made, with the entries (card_details.hh): this only turns
    // them into the header, once per word. It used to run the analyzer and
    // the construction catalogue in Lua and query four dictionaries here,
    // inside the first frame of every word (2026-10-06).
    static std::string cachedFor;
    static KaiwaUI::WordCardModel cardModel;
    const bool lookupSettled = hasWordInfo || (info.ok && !isLoading);
    const CardDetails *details = info.details.get();
    if (cachedFor != snippet || !lookupSettled)
    {
        std::string inflectionLabel;
        if (details != nullptr && details->inflectionFamily == "combination")
        {
            inflectionLabel = ui::term("card.inflection.", details->inflectionKey);
        }
        else if (details != nullptr && details->inflectionFamily == "form")
        {
            inflectionLabel = ui::term("grammar.term.", details->inflectionKey);
        }
        cardModel = details != nullptr
                        ? KaiwaUI::buildWordCardModel(snippet, details->dictionaryForm, details->dictionaryReading,
                                                      details->gloss, details->constructions, inflectionLabel)
                        : KaiwaUI::buildWordCardModel(snippet, "", "", "", {}, "");
        s_cardConjugation.clear();
        s_cardConjugationEntry = 0;
        s_cardAccents.clear();
        s_cardPartsOfSpeech = {};
        if (details != nullptr)
        {
            for (const auto &row : details->conjugation)
            {
                s_cardConjugation.push_back({row.label, row.form, row.highlighted});
            }
            s_cardConjugationEntry = details->conjugationEntry;
            s_cardAccents = details->accents;
            s_cardPartsOfSpeech = details->partsOfSpeech;
        }
        if (lookupSettled)
        {
            // Pinned only once the entry is in (or the lookup finished with
            // none, a construction on its own).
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
    // The forget counter (#368): read by the worker once it recorded this
    // lookup, so the count shown includes today's meeting.
    if (hasWordInfo)
    {
        if (const auto stats = snippetProcessor.lookupStats(snippet))
        {
            view.lookups = stats->count;
            view.firstSeen = stats->firstSeen;
        }
    }
    // The relationships panel's answer, for this word only.
    static std::string s_relationsFor;
    static std::optional<KaiwaUI::RelationshipsView> s_relations;
    static uint64_t s_relationsAsked = 0;
    if (s_relationsFor != snippet)
    {
        s_relationsFor = snippet;
        s_relations.reset();
        ++s_relationsAsked; // an answer still out is for the last word
    }
    view.relations = s_relations;
    if (hasWordInfo)
    {
        primeWordInfoWindow();
        for (const auto &wordInfo : info.getWords())
        {
            view.entries.push_back({wordInfo.getId(), wordInfo.getSurface(), wordInfo.getKanji(),
                                    wordInfo.getReadings(), wordInfo.getMeanings(), wordInfo.getExamples(),
                                    myWords().ids.contains(wordInfo.getId())});
        }
        // The known words are built by the warm-up; until they are, nothing
        // is marked known and nothing is reordered, rather than this frame
        // reading two databases to build them.
        const auto &knownWords = Notes::KnownWords::shared();
        const bool knownReady = knownWords.built();
        view.iPlusOne = Settings::SettingsManager::get().getBool("card.examples.i_plus_one", false);
        view.knownWordsEmpty = !knownReady || knownWords.empty();
        view.exampleWordsPending = info.exampleWordsPending();
        // i+1 first (spec 032 T061): each entry's fetched examples, in the
        // order SentenceSearch.rank gives them against the known words, once
        // the sentences are words. Ranked in the background: Lua.
        if (knownReady && view.iPlusOne && s_cardState.page == KaiwaUI::Card::Page::Examples &&
            !view.exampleWordsPending)
        {
            static std::string orderedFor;
            static uint64_t orderedKnown = 0;
            static std::map<uint32_t, std::vector<std::size_t>> orders;
            static std::string askedFor;
            static uint64_t askedKnown = 0;
            const uint64_t generation = knownWords.generation();
            if ((orderedFor != snippet || orderedKnown != generation) &&
                (askedFor != snippet || askedKnown != generation))
            {
                askedFor = snippet;
                askedKnown = generation;
                std::vector<std::pair<uint32_t, std::vector<ExampleSentence>>> entries;
                for (const auto &entry : view.entries)
                {
                    entries.emplace_back(entry.id, entry.examples);
                }
                KaiwaUI::Tasks::run(
                    [entries = std::move(entries), snippet, generation]
                    {
                        auto ranked = exampleOrders(entries);
                        KaiwaUI::Tasks::post(
                            [ranked = std::move(ranked), snippet, generation]() mutable
                            {
                                orders = std::move(ranked);
                                orderedFor = snippet;
                                orderedKnown = generation;
                            });
                    });
            }
            if (orderedFor == snippet)
            {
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
        }
        // Which example words the learner knows (spec 032 T060), asked each
        // frame the examples are open, so a word just added is known at once.
        // The set is in memory: a lookup, not a query.
        if (knownReady && s_cardState.page == KaiwaUI::Card::Page::Examples)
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
        // The kanji with their KANJIDIC facts and look-alikes (#338, spec
        // 032 T046), made by the worker; their strokes come from the stroke
        // cache, which asks the corpus in the background.
        if (details != nullptr)
        {
            for (const auto &row : details->kanji)
            {
                view.kanji.push_back(
                    {row.cp, row.kun, row.on, row.meanings, row.strokeCount, &KaiwaUI::kanjiStrokesFor(row.cp), {}});
                for (const auto &look : row.lookAlikes)
                {
                    view.kanji.back().lookAlikes.push_back({look.codepoint, look.literal, look.onlyInTarget,
                                                            look.onlyInThis,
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
            // The local record is a file and a query: asked in the
            // background, and Save reads as not saved until it answers.
            s_saved = false;
            KaiwaUI::Tasks::run(
                [snippet, word]
                {
                    const bool saved = KaiwaUI::Flashcards::isSaved(word);
                    KaiwaUI::Tasks::post(
                        [snippet, saved]
                        {
                            if (s_actionsFor == snippet)
                            {
                                s_saved = s_saved || saved;
                            }
                        });
                });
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
        sink.save = [&word, &top, &view, details, topId]
        {
            const std::string reading = !cardModel.dictionaryReading.empty() && cardModel.dictionaryReading != word
                                            ? cardModel.dictionaryReading
                                            : std::string();
            KaiwaUI::Flashcards::Note note{word, reading, cardModel.gloss};
            note.scanned = top.getSurface();
            if (details)
            {
                note.partOfSpeech = details->partsOfSpeech.jmdict;
            }
            // The example the Examples page puts first (i+1 order when that
            // ran), else the first fetched; none until examples arrive.
            const auto &examples = !view.entries.empty() && !view.entries.front().examples.empty()
                                       ? view.entries.front().examples
                                       : top.getExamples();
            if (!examples.empty())
            {
                note.sentence = examples.front().japanese;
                note.translation = examples.front().translation;
            }
            s_saveMessage.clear();
            // Senses and level are queries: in the background, as the save is.
            KaiwaUI::Tasks::run(
                [note = std::move(note), shown = top.getMeanings(), topId]() mutable
                {
                    {
                        auto search = SnippetProcessor::get().lockSearch();
                        if (search)
                        {
                            // The glosses the card shows, by sense: the
                            // senses the learner hid stay out of the card.
                            const std::unordered_set<std::string> visible(shown.begin(), shown.end());
                            for (const auto &sense : search->jmdict->senses_by_id(topId))
                            {
                                std::vector<std::string> glosses;
                                for (const auto &gloss : sense.glosses)
                                {
                                    if (visible.contains(gloss))
                                    {
                                        glosses.push_back(gloss);
                                    }
                                }
                                if (!glosses.empty())
                                {
                                    note.senses.push_back(std::move(glosses));
                                }
                            }
                            note.jlptLevel = search->jlpt->level_by_word(note.word);
                        }
                    }
                    KaiwaUI::Flashcards::save(note);
                });
        };
        sink.hear = [&word]
        {
            // The system's own synthesiser, not a recording (US5). Choosing
            // the voice walks SAPI's: in the background, and the row says it
            // is speaking from the press.
            if (word.empty())
            {
                return;
            }
            s_speakingUntil = ImGui::GetTime() + kSpeakingSeconds;
            KaiwaUI::Tasks::run(
                [word]
                {
                    if (!KaiwaUI::Speech::speakJapanese(word))
                    {
                        KaiwaUI::Tasks::post([] { s_speakingUntil = 0.0; });
                    }
                });
        };
        sink.setupVoice = []
        {
            // Windows' voice stores are asked in the background; the popup
            // opens when they answer (voicePopup, below).
            KaiwaUI::Tasks::run(
                []
                {
                    Kaiwa::Speech::VoiceSetup setup = voiceSetupForThisSystem();
                    KaiwaUI::Tasks::post(
                        [setup = std::move(setup)]() mutable
                        {
                            s_voiceSetup = std::move(setup);
                            s_voiceSetupResult.clear();
                            s_voicePopupWanted = true;
                        });
                });
        };
        sink.voicePopup = []
        {
            if (s_voicePopupWanted)
            {
                s_voicePopupWanted = false;
                ImGui::OpenPopup(ui::label("card.voice.title"));
            }
            drawVoiceSetupPopup();
        };
        sink.relationships = [topId, &word]
        {
            // One query per press, from the search layer (research R9), in
            // the background; the panel says it is looking until it answers.
            s_relations.reset();
            const uint64_t asked = ++s_relationsAsked;
            KaiwaUI::Tasks::run(
                [topId, reading = cardModel.dictionaryReading, word = word, asked]
                {
                    KaiwaUI::RelationshipsView found;
                    {
                        auto search = SnippetProcessor::get().lockSearch();
                        found = search ? KaiwaUI::relationshipsView(
                                             KaiwaUI::gatherRelationships(*search, topId, reading, word))
                                       : KaiwaUI::relationshipsView({});
                    }
                    KaiwaUI::Tasks::post(
                        [found = std::move(found), asked]() mutable
                        {
                            if (s_relationsAsked == asked)
                            {
                                s_relations = std::move(found);
                            }
                        });
                });
        };
    }
    // A related word or an example's word: the card moves to it, as a lookup
    // of it, so the row and its panels reset.
    sink.openWord = [](const std::string &other) { SnippetProcessor::get().addSnippet(other); };
    sink.exampleWords = [] { SnippetProcessor::get().requestExampleWords(); };
    sink.myWords = [](uint32_t entryId, bool add)
    {
        // A write to the user database, then the known words read again:
        // both in the background; the mark follows when the write is in.
        KaiwaUI::Tasks::run(
            [entryId, add]
            {
                const bool done = add ? Notes::notesAddWord(entryId, 0) : Notes::notesRmWord(entryId, 0);
                if (!done)
                {
                    return;
                }
                // The examples mark it known once this is in.
                Notes::KnownWords::shared().refresh();
                KaiwaUI::Tasks::post(
                    [entryId, add]
                    {
                        if (add)
                        {
                            myWords().ids.insert(entryId);
                        }
                        else
                        {
                            myWords().ids.erase(entryId);
                        }
                    });
            });
    };
    sink.iPlusOneChanged = [](bool on)
    {
        Settings::SettingsManager::get().setBool("card.examples.i_plus_one", on);
#ifndef KAIWA_UI_TESTS
        KaiwaUI::Tasks::saveSettings();
#endif
    };

    KaiwaUI::Card::drawBody(view, s_cardState, sink);

    ImGui::End();

    kaiwaClearToGround();
}
