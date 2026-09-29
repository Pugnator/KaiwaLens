#include "backends/imgui_impl_glfw.h"
#include "misc/cpp/imgui_stdlib.h"
#include "imgui_internal.h" // SetKeyOwner: the card owns Space
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <cfloat>
#include <unordered_set>
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/display.hh"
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
#include "nihongo/grammar/constructions.hh"
#include "nihongo/grammar/word_analyzer.hh"
#include "nihongo/pitch_accent.hh"
#include "tour_anchors.hh"
#include "tour_script.hh"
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

/** The pitch pattern as a picture: the dictionary diagram.
 *
 *  The hover already said what the contour means, in four careful
 *  sentences. But a sentence describing a line is not the line, and the
 *  reader who cannot yet read the notation on the card is exactly the
 *  reader hovering it — so the explanation was made of the same material
 *  as the thing it was explaining.
 *
 *  This is the shape every Japanese dictionary and OJAD draws: one dot per
 *  mora, placed on a high row or a low row, joined left to right. The
 *  picture carries the fall; the sentences below it name what the picture
 *  shows, which is the right way round.
 *
 *  The last dot is a following particle, drawn hollow because it is not
 *  part of the word. It has to be here: 平板 and 尾高 are identical across
 *  every mora of the word itself and differ only in what happens to が, so
 *  a diagram that stops at the word edge cannot tell them apart — which is
 *  the one distinction this whole feature exists to make (#341).
 *
 *  Geometry inline, like drawPitchReading below it and for the same
 *  reason: every column is measured with the live font, and the part that
 *  could be WRONG — which mora is high, whether the particle stays up — is
 *  getMoraPitches and isFollowingParticleHigh, which have their own tests.
 */
static void drawPitchDiagram(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
                             bool particleHigh)
{
    if (morae.empty() || pitches.size() != morae.size())
    {
        return;
    }

    const float font = ImGui::GetFontSize();
    const float radius = std::max(2.5f, font * 0.13f);
    const float rowGap = font * 0.80f; // high row to low row
    const float colGap = font * 0.30f;

    // A particle, so the word's last mora has something to fall onto. が
    // because it is the one the sentences below name.
    static const char *kParticle = "\xE3\x81\x8C"; // が

    // Column widths from the live font: the dots must sit over their kana,
    // and kana are not all one width (ん against きょ).
    std::vector<float> width;
    width.reserve(morae.size() + 1);
    for (const auto &mora : morae)
    {
        width.push_back(std::max(ImGui::CalcTextSize(mora.c_str()).x, radius * 2.0f) + colGap);
    }
    width.push_back(std::max(ImGui::CalcTextSize(kParticle).x, radius * 2.0f) + colGap);

    float total = 0.0f;
    for (const float w : width)
    {
        total += w;
    }

    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float yHigh = origin.y + radius + 1.0f;
    const float yLow = yHigh + rowGap;
    const float yLabel = yLow + radius + font * 0.25f;

    // Every centre before anything is drawn: the joining line is one run
    // through them, and it cannot be drawn a segment at a time without
    // knowing where the next dot lands.
    std::vector<ImVec2> centre;
    centre.reserve(width.size());
    float x = origin.x;
    for (std::size_t i = 0; i < morae.size(); ++i)
    {
        centre.emplace_back(x + width[i] * 0.5f, pitches[i] == Nihongo::MoraPitch::High ? yHigh : yLow);
        x += width[i];
    }
    centre.emplace_back(x + width.back() * 0.5f, particleHigh ? yHigh : yLow);

    ImDrawList *draw = ImGui::GetWindowDrawList();
    // The same colour the card's overline uses, because it is the same
    // notation said a second way; two colours would read as two facts.
    const ImU32 colour = ImGui::GetColorU32(ImGuiCol_PlotHistogram);

    for (std::size_t i = 1; i < centre.size(); ++i)
    {
        draw->AddLine(centre[i - 1], centre[i], colour, 1.5f);
    }
    for (std::size_t i = 0; i < morae.size(); ++i)
    {
        draw->AddCircleFilled(centre[i], radius, colour, 12);
    }
    // Hollow, over the popup's own background rather than a hole in the
    // line: filled would make the particle look like part of the word.
    draw->AddCircleFilled(centre.back(), radius, ImGui::GetColorU32(ImGuiCol_PopupBg), 12);
    draw->AddCircle(centre.back(), radius, colour, 12, 1.5f);

    const ImU32 ink = ImGui::GetColorU32(ImGuiCol_Text);
    const ImU32 inkSoft = ImGui::GetColorU32(ImGuiCol_TextDisabled);
    x = origin.x;
    for (std::size_t i = 0; i < morae.size(); ++i)
    {
        const float w = ImGui::CalcTextSize(morae[i].c_str()).x;
        draw->AddText(ImVec2(x + (width[i] - w) * 0.5f, yLabel), ink, morae[i].c_str());
        x += width[i];
    }
    // Dimmer than the word: it is context, not the entry.
    const float particleWidth = ImGui::CalcTextSize(kParticle).x;
    draw->AddText(ImVec2(x + (width.back() - particleWidth) * 0.5f, yLabel), inkSoft, kParticle);

    // Reserve what was painted. A draw list does not move the cursor, and
    // every line of the tooltip below depends on this being right.
    ImGui::Dummy(ImVec2(total, (yLabel - origin.y) + ImGui::GetTextLineHeight()));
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
static void drawPitchTooltip(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
                             const std::vector<int> &accents)
{
    const int accent = accents.front();
    const std::size_t moraCount = morae.size();

    ImGui::BeginTooltip();
    ImGui::PushTextWrapPos(ImGui::GetFontSize() * 18.0f);
    ImGui::TextUnformatted(ui::tr("card.pitch.heading"));
    ImGui::Separator();

    // The picture first. What follows names what it shows, which is a
    // caption; the other order is a definition of a thing not yet seen.
    ImGui::Spacing();
    drawPitchDiagram(morae, pitches, Nihongo::isFollowingParticleHigh(accent, moraCount));
    ImGui::Spacing();

    if (const auto cat = Nihongo::getPitchCategory(accent, moraCount))
    {
        // The category arrives as a token ("heiban"); its name and what it
        // sounds like are phrases, so the learner reads them in their own
        // language (spec 024, research R17 F11). The Japanese stays.
        ImGui::Text("%s %s", Nihongo::pitchCategoryJapanese(*cat),
                    ui::term("card.pitch.name.", Nihongo::pitchCategoryName(*cat)).c_str());
        ImGui::TextWrapped("%s", ui::tr(ui::keyFor("card.pitch.desc.", Nihongo::pitchCategoryName(*cat))));
        ImGui::Spacing();
    }

    if (accent == 0)
    {
        ImGui::TextWrapped("%s", ui::tr("card.pitch.flat"));
    }
    else
    {
        ImGui::TextWrapped("%s", ui::fill("card.pitch.falls_after", {{"mora", ui::number(accent)}}).c_str());
    }
    // Which line: the diagram above has one and so does the card. The
    // sentence explained the card's notation and read, with a picture now
    // in view, as if it were explaining the picture.
    ImGui::TextWrapped("%s", ui::tr("card.pitch.notation"));
    ImGui::TextWrapped("%s", Nihongo::isFollowingParticleHigh(accent, moraCount) ? ui::tr("card.pitch.particle_high")
                                                                                 : ui::tr("card.pitch.particle_low"));

    // One entry in six carries several accepted accents (pitch_accent.hh).
    // The card draws the first; saying so is better than leaving the reader
    // to wonder why the other numbers have no line.
    if (accents.size() > 1)
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", ui::tr("card.pitch.several"));
    }

    ImGui::Spacing();
    ImGui::TextDisabled("%s", ui::tr("card.pitch.source"));
    ImGui::PopTextWrapPos();
    ImGui::EndTooltip();
}

/** Draw @p kana with the Tokyo pitch contour for the first accent in
 *  @p accents: an overline above the high morae and a drop tick where the
 *  pitch falls (#341). After it, the accent number(s) and the shape name.
 *  Declines silently when the contour cannot describe this reading —
 *  drawing a wrong contour teaches something false (pitch_accent.hh's own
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
        label += ui::term("card.pitch.name.", Nihongo::pitchCategoryName(*cat));
    }
    ImGui::SameLine();
    ImGui::TextDisabled("%s", label.c_str());
    ImGui::EndGroup();

    if (ImGui::IsItemHovered())
    {
        drawPitchTooltip(morae, pitches, accents);
    }
}

/// Draw one word as ruby over its base text (#289, section 3), through the one
/// Japanese text widget (spec 025 US1). @p id scopes the word's item.
void drawFuriganaSegments(const std::vector<Nihongo::FuriganaSegment> &segments, const char *id)
{
    if (segments.empty())
    {
        return;
    }
    // Through the one widget (spec 025 US1): a single word whose ruby is
    // already aligned. The alignment is decided in core; this only draws.
    JText::Token token;
    for (const auto &segment : segments)
    {
        token.text += segment.text;
    }
    token.rubySegments = segments;
    JText::Request request;
    request.tokens.push_back(std::move(token));
    request.fontSize = ImGui::GetFontSize();
    request.rubyScale = 0.5f;
    request.lineGap = 1.0f;
    const JText::Layout layout = JText::layout(request, JText::measureWithCurrentFont());
    JText::draw(id, layout, request.tokens);
}

/// Ruby for the dictionary form: 食べる over たべる.
void drawFuriganaRun(const std::string &surface, const std::string &reading)
{
    drawFuriganaSegments(Nihongo::distributeFurigana(surface, reading), "head");
}

/// One example sentence: its words coloured, each a way into its own card -
/// the treatment the popups give a captured line, asked for on the card
/// (field report, 2026-09-25). Words the dictionary could not place stay
/// in ink and do nothing. Wrapping is by word, since each word is its own
/// item. @p openWord receives the word clicked, if any.
void drawExampleSentence(const ExampleSentence &example, std::size_t exampleIndex, std::string &openWord)
{
    RECORD_CALL();
    const std::string number =
        ui::fill("card.numbered", {{"index", ui::number(static_cast<long long>(exampleIndex))}, {"text", ""}});
    if (example.tokens.empty())
    {
        ImGui::TextWrapped("%s", (number + example.japanese).c_str());
    }
    else
    {
        ImGui::TextUnformatted(number.c_str());
        ImGui::SameLine(0.0f, 0.0f);
        // The widget (spec 025 US1): every placed word an item, in five
        // cycled hues so neighbours differ, wrapped between words.
        JText::Request request;
        std::vector<std::size_t> source; // widget token -> example token
        int hue = 0;
        for (std::size_t i = 0; i < example.tokens.size(); ++i)
        {
            const auto &token = example.tokens[i];
            if (token.text.find('\n') != std::string::npos)
            {
                // The corpus's own line break; the card wraps for itself.
                continue;
            }
            JText::Token word;
            word.text = token.text;
            word.actionable = token.lookup;
            word.role = token.lookup
                            ? static_cast<JText::ColourRole>(static_cast<int>(JText::ColourRole::ExampleWord0) +
                                                             (hue++ % KaiwaPalette::kExampleWords))
                            : JText::ColourRole::Ink;
            request.tokens.push_back(std::move(word));
            source.push_back(i);
        }
        request.fontSize = ImGui::GetFontSize();
        request.wrap = ImGui::GetContentRegionAvail().x;
        const JText::Layout layout = JText::layout(request, JText::measureWithCurrentFont());
        ImGui::PushID(static_cast<int>(exampleIndex));
        const JText::Interaction seen = JText::draw("ex", layout, request.tokens);
        ImGui::PopID();
        if (seen.hovered >= 0 && static_cast<std::size_t>(seen.hovered) < source.size())
        {
            const auto &token = example.tokens[source[static_cast<std::size_t>(seen.hovered)]];
            const bool kana = token.reading.empty() || token.reading == token.word;
            ImGui::SetTooltip(
                "%s",
                kana ? ui::fill("card.example.kana_word", {{"word", token.word}, {"meaning", token.meaning}}).c_str()
                     : ui::fill("card.example.word",
                                {{"word", token.word}, {"reading", token.reading}, {"meaning", token.meaning}})
                           .c_str());
        }
        if (seen.clicked >= 0 && static_cast<std::size_t>(seen.clicked) < source.size())
        {
            openWord = example.tokens[source[static_cast<std::size_t>(seen.clicked)]].text;
        }
    }
    if (!example.translation.empty())
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", example.translation.c_str());
        ImGui::PopTextWrapPos();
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
    return ui::key("card.voice.status.missing");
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
    ImGui::TextUnformatted(ui::tr(voiceStatusKey(s_voiceSetup.status)));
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
    const char *labels[3] = {offerAction ? voiceActionLabel(s_voiceSetup.status) : nullptr,
                             ui::label("card.voice.open_settings"), ui::label("card.voice.close")};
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
            s_voiceSetup = Kaiwa::Speech::japaneseVoiceSetup();
        }
    }
    place();
    if (ImGui::Button(ui::label("card.voice.open_settings"), ImVec2(stackedWidth, 0.0f)))
    {
        // The route for someone who would rather not hand us a UAC prompt.
        Kaiwa::Speech::openLanguageSettings();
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
    // Spec 023: the focus tour lights the card by where its window is.
    TourAnchors::reportHostWindow(Tour::Anchor::CardWindow);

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

    // 食べる
    // What to display:
    // 1. The word info (kanji, reading, meaning)
    // 2. The snippet (the text that was selected)
    const auto infoPtr = snippetProcessor.snapshot(); // shared_ptr copy, no deep copy
    const SnippetInfo &info = *infoPtr;
    const bool hasWordInfo = info.ok && !info.getWords().empty();

    // Measure the header's actual content and reuse that height on the next
    // frame.  A fixed 58% split left a conspicuous empty slab beneath short
    // words and stole most of a small window from the meanings.  The floor
    // avoids the clipped-auto-size trap; the ceiling leaves a useful content
    // pane and gives unusually long headers their own scrollbar.
    static float measuredHeaderHeight = 150.0f;
    const float availableHeight = ImGui::GetContentRegionAvail().y;
    const float headerCeiling = (std::max)(96.0f, availableHeight - 128.0f);
    const float headerHeight = (std::max)(96.0f, (std::min)(measuredHeaderHeight, headerCeiling));
    ImGui::BeginChild("##card_header", ImVec2(0.0f, headerHeight));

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
        const bool lookupSettled = hasWordInfo || (info.ok && !isLoading);
        if (cachedFor != snippet || !lookupSettled)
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
                        // A key for the combination, not English words
                        // joined with spaces: "polite negative past" is one
                        // phrase, ordered as each language orders it
                        // (spec 024, research R17 F9).
                        std::string combination;
                        const auto add = [&combination](const char *part)
                        { combination += (combination.empty() ? "" : "_") + std::string(part); };
                        if (c.formality == "polite")
                        {
                            add("polite");
                        }
                        if (c.polarity == "negative")
                        {
                            add("negative");
                        }
                        if (c.tense == "past")
                        {
                            add("past");
                        }
                        if (!combination.empty())
                        {
                            inflectionLabel = ui::term("card.inflection.", combination);
                        }
                        else if (!c.form_type.empty() && c.form_type != "plain")
                        {
                            inflectionLabel = ui::term("grammar.term.", c.form_type);
                        }
                    }
                }
                catch (const std::exception &e)
                {
                    // No analysis, no bracket — the header still stands.
                    LOG_DEBUG("Word card: no inflection label for {}: {}\n", snippet, e.what());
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
                    s_cardAccents =
                        Nihongo::parseAccentTypes(search->unidict->accent_type_by_surface(dictForm, dictReading));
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
                cachedFor = snippet; // only pin the cache once the entry is in
            }
            else if (info.ok && !isLoading)
            {
                // Finished with no entry (a construction on its own): pin it
                // too, or this block re-enters Lua every frame.
                cachedFor = snippet;
            }
        }

        constexpr float kHeaderScale = 2.0f;
        // Keep the full word visible at the minimum window width.  Resizing
        // wider restores the intended 2x headline; resizing narrower scales
        // only the headline, never the meanings or navigation.
        const float unscaledHeadlineWidth = ImGui::CalcTextSize(cardModel.surface.c_str()).x;
        const float headlineRoom = ImGui::GetContentRegionAvail().x - 4.0f;
        const float headlineScale =
            unscaledHeadlineWidth > 0.0f
                ? (std::max)(0.35f, (std::min)(kHeaderScale, headlineRoom / unscaledHeadlineWidth))
                : kHeaderScale;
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

        ImGui::SetWindowFontScale(headlineScale);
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
                ImGui::TextUnformatted(ui::tr("card.stem"));
                ImGui::TextWrapped("%s", ui::tr("card.stem.explained"));
                if (!cardModel.dictionaryForm.empty())
                {
                    ImGui::TextWrapped("%s",
                                       ui::fill("card.dictionary_form", {{"form", cardModel.dictionaryForm}}).c_str());
                }
            }
            else
            {
                ImGui::TextUnformatted(hoveredSpan->label.c_str()); //-V1004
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
                    ImGui::TextWrapped("%s", ui::tr("card.ending.explained"));
                    if (!cardModel.dictionaryForm.empty())
                    {
                        ImGui::TextWrapped(
                            "%s", ui::fill("card.dictionary_form", {{"form", cardModel.dictionaryForm}}).c_str());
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
            ImGui::SetItemTooltip("%s", ui::tr("card.inflected_reading.tip"));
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
                    ImGui::TextDisabled("%s",
                                        ui::plural("card.kanji.strokes", static_cast<long long>(row.strokes)).c_str());
                }
                if (row.kun.empty() && row.on.empty() && row.meanings.empty())
                {
                    ImGui::TextDisabled("%s", ui::tr("card.kanji.no_entry"));
                }
                ImGui::PopTextWrapPos();
                ImGui::EndTooltip();
                break;
            }
        }

        if (isLoading)
        {
            ImGui::TextDisabled("%s", ui::tr("card.looking_up"));
        }
        else if (!hasWordInfo && !cardModel.constructions.empty())
        {
            // A construction on its own (～てからでなければ): no dictionary
            // has it, and its pieces are not what was asked about. What it
            // means is the answer, as the Grammar panel would say it.
            for (const auto &span : cardModel.constructions)
            {
                ImGui::TextUnformatted((span.fullName.empty() ? span.label : span.fullName).c_str());
                if (!span.meaning.empty())
                {
                    ImGui::TextWrapped("%s", span.meaning.c_str());
                }
            }
        }
        else if (!hasWordInfo)
        {
            ImGui::TextDisabled("%s", ui::tr("card.no_entry"));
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
                ImGui::SetItemTooltip("%s", ui::tr("card.dictionary_form.tip"));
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
                // A count, not an ordinal made in code ("5th"), and the date
                // from Windows in the interface language, not strftime's
                // English month (spec 024, research R10, R11).
                const std::string firstSeen = ui::shortDate(s_lookupStats.firstSeen);
                const long long n = s_lookupStats.count;
                ImGui::TextDisabled("%s", ui::plural("card.lookups", n, {{"date", firstSeen}}).c_str());
                ImGui::SetItemTooltip("%s", ui::fill("card.lookups.tip", {{"date", firstSeen}}).c_str());
            }

            // ── The action row (spec 022, US3) ───────────────────────────
            //
            // Save, Grammar, Relationships, Hear. An action that cannot run
            // here is not drawn; why is one hover away on the (?) that ends
            // the row. What an action found shows under the row, and stays
            // until the card moves to another word.
            const auto &top = info.getWords().front();
            const std::string &word = cardModel.dictionaryForm.empty() ? cardModel.surface : cardModel.dictionaryForm;
            static std::string s_actionsFor;
            enum class ActionPanel
            {
                None,
                Grammar,
                Relationships
            };
            static ActionPanel s_panel = ActionPanel::None;
            static KaiwaUI::RelationshipsView s_relations;
            static std::string s_saveMessage;
            static bool s_saved = false;
            if (s_actionsFor != snippet)
            {
                s_actionsFor = snippet;
                s_panel = ActionPanel::None;
                s_relations = {};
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

            // Read, never computed here. Asking SAPI costs COM apartment
            // setup and a walk of every installed voice; doing that inside a
            // frame froze the first card into a black window (field report,
            // 2026-09-06). Startup primes it off the UI thread.
            const auto voices = KaiwaUI::Speech::japaneseVoiceAvailability();
            const auto actions = KaiwaUI::cardActions(
                {top.getId(), cardModel.constructions.size(), voices == KaiwaUI::Speech::VoiceAvailability::Present});
            std::string hiddenReasons;
            bool firstInRow = true;
            const auto nextInRow = [&firstInRow]
            {
                if (!firstInRow)
                {
                    ImGui::SameLine();
                }
                firstInRow = false;
            };
            ImGui::Spacing();
            for (const auto &action : actions)
            {
                if (!action.available && action.kind != KaiwaUI::CardAction::Kind::Hear)
                {
                    hiddenReasons +=
                        (hiddenReasons.empty() ? "" : "\n") + std::string(ui::tr(action.unavailableReason));
                    continue;
                }
                switch (action.kind)
                {
                case KaiwaUI::CardAction::Kind::Save:
                    nextInRow();
                    if (KaiwaUI::Flashcards::saving())
                    {
                        ImGui::TextDisabled("%s", ui::tr("card.action.saving"));
                    }
                    else if (s_saved)
                    {
                        ImGui::TextDisabled("%s", ui::tr("card.action.saved"));
                        ImGui::SetItemTooltip("%s", ui::tr("card.action.saved.tip"));
                    }
                    else
                    {
                        if (ImGui::SmallButton(ui::label("card.action.save")))
                        {
                            const std::string reading =
                                !cardModel.dictionaryReading.empty() && cardModel.dictionaryReading != word
                                    ? cardModel.dictionaryReading
                                    : std::string();
                            if (KaiwaUI::Flashcards::save({word, reading, cardModel.gloss}))
                            {
                                s_saveMessage.clear();
                            }
                        }
                        ImGui::SetItemTooltip("%s", ui::tr("card.action.save.tip"));
                    }
                    break;
                case KaiwaUI::CardAction::Kind::Grammar:
                    nextInRow();
                    if (ImGui::SmallButton(ui::label("card.action.grammar")))
                    {
                        s_panel = s_panel == ActionPanel::Grammar ? ActionPanel::None : ActionPanel::Grammar;
                    }
                    break;
                case KaiwaUI::CardAction::Kind::Relationships:
                    nextInRow();
                    if (ImGui::SmallButton(ui::label("card.action.relations")))
                    {
                        if (s_panel == ActionPanel::Relationships)
                        {
                            s_panel = ActionPanel::None;
                        }
                        else
                        {
                            // One query per press, from the search layer
                            // (research R9) - never per frame.
                            auto search = SnippetProcessor::get().lockSearch();
                            s_relations = search ? KaiwaUI::relationshipsView(KaiwaUI::gatherRelationships(
                                                       *search, top.getId(), cardModel.dictionaryReading, word))
                                                 : KaiwaUI::relationshipsView({});
                            s_panel = ActionPanel::Relationships;
                        }
                    }
                    break;
                case KaiwaUI::CardAction::Kind::Hear:
                {
                    // Windows' own synthesiser, not a recording. The audio
                    // dictionary holds metadata for 6,332 of 248,888
                    // sentences and no audio at all, so a recording is not
                    // an answer this card could give; a voice can say any
                    // word, with no download and no network (US5).
                    if (voices == KaiwaUI::Speech::VoiceAvailability::Unknown)
                    {
                        // Not known yet. Saying nothing beats blocking to
                        // find out, and beats claiming an answer we do not
                        // have.
                        break;
                    }
                    nextInRow();
                    if (action.available)
                    {
                        if (ImGui::SmallButton(ui::label("card.hear_it")) && !word.empty())
                        {
                            KaiwaUI::Speech::speakJapanese(word);
                        }
                        ImGui::SetItemTooltip("%s", ui::tr("card.hear_it.tip"));
                        ImGui::SameLine();
                        ImGui::TextDisabled(
                            "%s", ui::fill("card.voice.computer_note", {{"voice", KaiwaUI::Speech::synthesisedLabel()}})
                                      .c_str());
                    }
                    else
                    {
                        // An explanation the reader cannot act on is where
                        // this used to stop. The helper installs the voice
                        // (Lua module SpeechVoice).
                        if (ImGui::SmallButton(ui::label("card.hear_it.setup")))
                        {
                            s_voiceSetup = Kaiwa::Speech::japaneseVoiceSetup();
                            s_voiceSetupResult.clear();
                            ImGui::OpenPopup(ui::label("card.voice.title"));
                        }
                        drawVoiceSetupPopup();
                    }
                    break;
                }
                }
            }
            if (!hiddenReasons.empty())
            {
                nextInRow();
                ImGui::TextDisabled("(?)");
                ImGui::SetItemTooltip("%s", hiddenReasons.c_str());
            }

            if (!s_saveMessage.empty())
            {
                ImGui::TextWrapped("%s", s_saveMessage.c_str());
            }
            if (s_panel == ActionPanel::Grammar)
            {
                // The constructions the header already brackets, said in
                // full: the bracket's one-word label is a label, and this is
                // the explanation it stands for.
                for (const auto &span : cardModel.constructions)
                {
                    const std::string pattern =
                        KaiwaUI::cardUtf8Prefix(cardModel.surface, span.to)
                            .substr(KaiwaUI::cardUtf8Prefix(cardModel.surface, span.from).size());
                    ImGui::TextUnformatted(pattern.c_str());
                    ImGui::SameLine();
                    ImGui::TextDisabled("%s", (span.fullName.empty() ? span.label : span.fullName).c_str());
                    if (!span.meaning.empty())
                    {
                        ImGui::Indent();
                        ImGui::TextWrapped("%s", span.meaning.c_str());
                        ImGui::Unindent();
                    }
                }
            }
            if (s_panel == ActionPanel::Relationships)
            {
                if (s_relations.sections.empty())
                {
                    ImGui::TextDisabled("%s", ui::tr(s_relations.statementKey));
                }
                // Each word with its meaning: a list of homophones is only
                // useful if it says which one is "nine". Pointing at a word
                // shows its reading; clicking it opens its own card.
                std::string openWord;
                for (std::size_t s = 0; s < s_relations.sections.size(); ++s)
                {
                    const auto &section = s_relations.sections[s];
                    ImGui::TextDisabled("%s", ui::tr(section.labelKey));
                    ImGui::Indent();
                    for (std::size_t w = 0; w < section.words.size(); ++w)
                    {
                        const auto &related = section.words[w];
                        // A stable ID per place in the panel: the word is
                        // the label, and the same spelling can appear in two
                        // sections.
                        const std::string id =
                            related.word + "###related_" + std::to_string(s) + "_" + std::to_string(w);
                        if (ImGui::Selectable(id.c_str(), false, ImGuiSelectableFlags_None,
                                              ImGui::CalcTextSize(related.word.c_str())))
                        {
                            openWord = related.word;
                        }
                        if (ImGui::IsItemHovered())
                        {
                            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                            ImGui::SetTooltip(
                                "%s", related.reading.empty()
                                          ? ui::tr("card.relations.open")
                                          : ui::fill("card.relations.reading", {{"reading", related.reading}}).c_str());
                        }
                        if (!related.meaning.empty())
                        {
                            ImGui::SameLine();
                            ImGui::TextDisabled("%s", related.meaning.c_str());
                        }
                    }
                    ImGui::Unindent();
                }
                if (!openWord.empty())
                {
                    // The card moves to that word, as a lookup of it: the
                    // snippet changes, so the row and its panels reset.
                    SnippetProcessor::get().addSnippet(openWord);
                }
            }
        }
    }

    measuredHeaderHeight = (std::max)(96.0f, ImGui::GetCursorPosY() + ImGui::GetStyle().WindowPadding.y);
    ImGui::EndChild(); // ##card_header

    ImGui::Spacing();

    enum class CardPage
    {
        Word,
        Kanji,
        Examples
    };
    static CardPage activePage = CardPage::Word;

    // The navigation is a fixed right-hand rail.  It does not consume a row
    // of the short window and remains visible while the content pane scrolls.
    if (hasWordInfo)
    {
        const ImVec2 pageOrigin = ImGui::GetCursorPos();
        const ImVec2 pageAvail = ImGui::GetContentRegionAvail();
        const float railGap = ImGui::GetStyle().ItemSpacing.x;
        const float tabWidth = (std::max)(104.0f, ImGui::GetStyle().FramePadding.x * 2.0f +
                                                      (std::max)({ImGui::CalcTextSize(ui::tr("card.tab.word")).x,
                                                                  ImGui::CalcTextSize(ui::tr("card.tab.kanji")).x,
                                                                  ImGui::CalcTextSize(ui::tr("card.tab.examples")).x}));
        const float contentWidth = (std::max)(1.0f, pageAvail.x - tabWidth - railGap);

        ImGui::SetCursorPos(ImVec2(pageOrigin.x + contentWidth + railGap, pageOrigin.y));
        ImGui::BeginGroup();
        ImGui::PushID("##card_tabs");
        if (ImGui::Selectable(ui::label("card.tab.word"), activePage == CardPage::Word, ImGuiSelectableFlags_None,
                              ImVec2(tabWidth, 0.0f)))
        {
            activePage = CardPage::Word;
        }
        if (ImGui::Selectable(ui::label("card.tab.kanji"), activePage == CardPage::Kanji, ImGuiSelectableFlags_None,
                              ImVec2(tabWidth, 0.0f)))
        {
            activePage = CardPage::Kanji;
        }
        if (ImGui::Selectable(ui::label("card.tab.examples"), activePage == CardPage::Examples,
                              ImGuiSelectableFlags_None, ImVec2(tabWidth, 0.0f)))
        {
            activePage = CardPage::Examples;
        }
        ImGui::PopID();
        ImGui::EndGroup();

        const ImVec2 windowPos = ImGui::GetWindowPos();
        const ImVec2 separatorTop(windowPos.x + pageOrigin.x + contentWidth + railGap * 0.5f,
                                  windowPos.y + pageOrigin.y);
        ImGui::GetWindowDrawList()->AddLine(separatorTop, ImVec2(separatorTop.x, separatorTop.y + pageAvail.y),
                                            ImGui::GetColorU32(ImGuiCol_Separator));

        ImGui::SetCursorPos(pageOrigin);
        ImGui::BeginChild("##card_page_content", ImVec2(contentWidth, pageAvail.y), ImGuiChildFlags_None);

        if (activePage == CardPage::Word)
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
                ImGui::TextUnformatted(
                    ui::fill("card.entry_of", {{"index", ui::number(static_cast<long long>(s_entryPage) + 1)},
                                               {"count", ui::number(static_cast<long long>(entryCount))}})
                        .c_str());
                ImGui::SameLine();
                if (ImGui::ArrowButton("##next_entry", ImGuiDir_Right))
                {
                    s_entryPage = (s_entryPage + 1) % entryCount;
                }
                ImGui::Separator();
            }

            const auto &wordInfo = words[static_cast<std::size_t>(s_entryPage)];
            const auto &kanjiForms = wordInfo.getKanji();
            if (kanjiForms.empty())
            {
                std::unordered_set<std::string> seenReadings;
                std::string plainReadings;
                for (const auto &reading : wordInfo.getReadings())
                {
                    if (!seenReadings.insert(reading).second)
                    {
                        continue;
                    }
                    if (!plainReadings.empty())
                    {
                        plainReadings += "  ";
                    }
                    plainReadings += reading;
                }
                if (!plainReadings.empty())
                {
                    ImGui::TextDisabled("%s", plainReadings.c_str());
                }
            }
            else
            {
                // One line per distinct RENDERING, not per reading: over the
                // scanned form two readings can show the same ruby, and the
                // card drew that line twice (field report, 2026-09-25).
                int readingLine = 0;
                for (const auto &line :
                     KaiwaUI::cardReadingLines(wordInfo.getSurface(), kanjiForms.front(), wordInfo.getReadings()))
                {
                    ImGui::PushID(readingLine++);
                    drawFuriganaSegments(line, "reading");
                    ImGui::PopID();
                }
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
                ++meaningIndex;
                ImGui::TextWrapped(
                    "%s", ui::fill("card.numbered",
                                   {{"index", ui::number(static_cast<long long>(meaningIndex))}, {"text", meaning}})
                              .c_str());
            }
            if (!hasMeaning)
            {
                ImGui::TextDisabled("%s", ui::tr("card.no_meanings"));
            }
        }

        if (activePage == CardPage::Kanji)
        {
            // Stroke-order diagrams (#194) plus each character's KANJIDIC
            // facts (#338), from the shared per-word cache — the same rows
            // back the headline hover tooltip.
            ensureKanjiRows(snippet, info);

            bool anyDrawn = false;
            for (const auto &row : s_kanjiRows)
            {
                ImGui::PushID(static_cast<int>(row.cp));
                if (KaiwaUI::drawKanjiStrokes(row.cp, 110.0f))
                {
                    if (ImGui::IsItemHovered())
                    {
                        KaiwaUI::drawKanjiZoom(row.cp, ImGui::GetItemRectMin());
                    }
                }
                else
                {
                    // No stroke order for it: the character itself, large, so
                    // the readings and meaning beside it say what they are of.
                    // Without it the row was readings of nothing visible.
                    std::string glyph;
                    const uint32_t cp = row.cp;
                    if (cp < 0x10000)
                    {
                        glyph += static_cast<char>(0xE0 | (cp >> 12));
                        glyph += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        glyph += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    else
                    {
                        glyph += static_cast<char>(0xF0 | (cp >> 18));
                        glyph += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                        glyph += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        glyph += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    ImGui::PushFont(nullptr, 64.0f);
                    ImGui::TextUnformatted(glyph.c_str());
                    ImGui::PopFont();
                }
                // Strokes or the glyph: either way the row now shows its character.
                anyDrawn = true;
                const bool hasFacts = !row.kun.empty() || !row.on.empty() || !row.meanings.empty();
                if (hasFacts)
                {
                    ImGui::SameLine();
                    ImGui::BeginGroup();
                    // Kun readings plain, on readings grey (in katakana, as
                    // KANJIDIC writes them). No hover text: the owner wants
                    // the readings shown, not explained (2026-09-29).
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
                        ImGui::PushTextWrapPos(ImGui::GetCursorPos().x + ImGui::GetContentRegionAvail().x);
                        ImGui::TextWrapped("%s", row.meanings.c_str());
                        ImGui::PopTextWrapPos();
                    }
                    if (row.strokes > 0)
                    {
                        ImGui::TextDisabled(
                            "%s", ui::plural("card.kanji.strokes", static_cast<long long>(row.strokes)).c_str());
                        ImGui::SetItemTooltip("%s", ui::tr("card.kanji.strokes.tip"));
                    }
                    ImGui::EndGroup();
                }
                ImGui::Separator();
                ImGui::PopID();
            }
            if (!anyDrawn)
            {
                ImGui::TextDisabled("%s", ui::tr("card.kanji.no_strokes"));
            }
        }

        if (activePage == CardPage::Examples)
        {
            bool hasExamples = false;
            bool needsSeparator = false;
            std::string openExampleWord;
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
                    // The entry's own headword with its reading and first
                    // meaning, not its number: "Entry 1869690" told the
                    // reader nothing (field report, 2026-09-25).
                    const auto &forms = wordInfo.getKanji();
                    const auto &readings = wordInfo.getReadings();
                    if (!forms.empty() && !readings.empty())
                    {
                        drawFuriganaRun(forms.front(), readings.front());
                    }
                    else if (!forms.empty() || !readings.empty())
                    {
                        ImGui::TextUnformatted((forms.empty() ? readings.front() : forms.front()).c_str());
                    }
                    if (!wordInfo.getMeanings().empty())
                    {
                        ImGui::SameLine();
                        ImGui::TextDisabled("%s", wordInfo.getMeanings().front().c_str());
                    }
                    needsSeparator = true;
                }
                ImGui::PushID(static_cast<int>(wordInfo.getId()));
                size_t exampleIndex = 0;
                for (const auto &example : examples)
                {
                    ++exampleIndex;
                    drawExampleSentence(example, exampleIndex, openExampleWord);
                    if (exampleIndex < examples.size())
                    {
                        ImGui::Separator();
                    }
                }
                ImGui::PopID();
            }
            if (!hasExamples)
            {
                // The examples pass runs in the background after the fast card.
                ImGui::TextDisabled("%s", ui::tr("card.no_examples"));
            }
            if (!openExampleWord.empty())
            {
                // As with a related word: the card moves to it, as a
                // lookup of it, so the row and its panels reset.
                SnippetProcessor::get().addSnippet(openExampleWord);
            }
        }

        ImGui::EndChild();
    }

    ImGui::End();

    kaiwaClearToGround();
}
