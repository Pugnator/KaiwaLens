/**
 * @file card_body.cc
 * @brief The word card's body, drawn from plain data (spec 031 T016). See
 *        the header. Moved out of word_info_window.cc, where the reasons
 *        for each measurement were first written; they travel with the code.
 */

#include "card_body.hh"

#include "card_pitch.hh"
#include "imgui.h"
#include "jtext/jtext_widget.hh"
#include "kaiwa_theme.hh"
#include "kanji_stroke_draw.hh"
#include "metrics/profiler.hh"
#include "nihongo/furigana.hh"
#include "nihongo/unicode_convert.hh"
#include "ui_text.hh"

#include <cstdint>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <unordered_set>

namespace ui = KaiwaUI::Text;

namespace KaiwaUI::Card
{

namespace
{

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
        ui::fill("card.numbered", {{"index", ui::number(static_cast<int64_t>(exampleIndex))}, {"text", ""}});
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
        int32_t hue = 0;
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
            // Known solid, new dotted (spec 032 T060): not by colour alone.
            if (token.counted)
            {
                word.mark = token.known ? JText::WordMark::Solid : JText::WordMark::Dotted;
            }
            word.role = token.lookup
                            ? static_cast<JText::ColourRole>(static_cast<int32_t>(JText::ColourRole::ExampleWord0) +
                                                             (hue++ % KaiwaPalette::kExampleWords))
                            : JText::ColourRole::Ink;
            request.tokens.push_back(std::move(word));
            source.push_back(i);
        }
        request.fontSize = ImGui::GetFontSize();
        request.wrap = ImGui::GetContentRegionAvail().x;
        const JText::Layout layout = JText::layout(request, JText::measureWithCurrentFont());
        ImGui::PushID(static_cast<int32_t>(exampleIndex));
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

std::string utf8Of(uint32_t cp)
{
    std::string glyph;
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
    return glyph;
}

template <typename F, typename... Args> void call(const F &f, Args &&...args)
{
    if (f)
    {
        f(std::forward<Args>(args)...);
    }
}

/// The item just drawn is @p part.
void place(const Sink &sink, const char *part)
{
    if (sink.placed)
    {
        sink.placed(part, ImGui::GetItemRectMin(), ImGui::GetItemRectMax());
    }
}

/// The scanned word with its grammar traced on it, and its tooltips.
void drawHeadline(const View &view)
{
    const WordCardModel &cardModel = view.header;
    constexpr float kHeaderScale = 2.0f;
    // Keep the full word visible at the minimum window width.  Resizing
    // wider restores the intended 2x headline; resizing narrower scales
    // only the headline, never the meanings or navigation.
    const float unscaledHeadlineWidth = ImGui::CalcTextSize(cardModel.surface.c_str()).x;
    const float headlineRoom = ImGui::GetContentRegionAvail().x - 4.0f;
    const float headlineScale = unscaledHeadlineWidth > 0.0f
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
    const float headRight = headPos.x + ImGui::GetContentRegionAvail().x;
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

    // Which bracket the mouse is on. Resolved here, where the geometry is,
    // and drawn further down once the header font scale is back to normal:
    // a bracket and its one-word label are annotations like the pitch mark,
    // and were the only ones on the card that could not say what they meant
    // (field report, 2026-09-13).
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
            // Centred under its bracket, but never past the panel's edge: a
            // label wider than a span near the start ran off the left and lost
            // its first characters.
            const float labelX =
                (std::max)(headPos.x, (std::min)((x1 + x2 - textSize.x) * 0.5f, headRight - textSize.x));
            draw->AddText(nullptr, labelSize, ImVec2(labelX, y + 2.0f), labelColour, span.label.c_str());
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
    // Which headline kanji the mouse is on - resolved while the header
    // metrics are still active, so the codepoint boundaries match the
    // pixels just drawn (#338: hover a kanji for its readings).
    uint32_t hoveredKanjiCp = 0;
    // A bracket wins over the character behind it: the stem's over-bracket
    // sits on top of the glyphs, and two tooltips in one frame stack on top
    // of each other.
    if (headHovered && view.hasEntry && !stemHovered && hoveredSpan == nullptr)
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

    // No NewLine() here, and that is the point. TextUnformatted has already
    // ended the line; a NewLine() after it bought a whole blank line of the
    // UNSCALED font plus its spacing, on every card. What DOES need clearing
    // is the draw list's work: the brackets and their labels are painted
    // straight onto the window, so layout knows nothing about them and the
    // next widget would sit on top. That is reserved here, and only when
    // something was actually drawn.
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
            // The plain inflections carry no catalogue entry - they are the
            // deinflection engine's answer, not a construction - so what they
            // have to say is which form this is and what it came from.
            if (hoveredSpan->fullName.empty() && hoveredSpan->meaning.empty())
            {
                ImGui::TextWrapped("%s", ui::tr("card.ending.explained"));
                if (!cardModel.dictionaryForm.empty())
                {
                    ImGui::TextWrapped("%s",
                                       ui::fill("card.dictionary_form", {{"form", cardModel.dictionaryForm}}).c_str());
                }
            }
        }
        ImGui::PopTextWrapPos();
        ImGui::EndTooltip();
    }

    // Reading of the inflected form, on its own line BELOW the word - beside
    // it, a long word pushed the kana off the card (#338 review).
    if (!cardModel.inflectedReading.empty() && cardModel.inflectedReading != cardModel.surface)
    {
        ImGui::TextDisabled("%s", cardModel.inflectedReading.c_str());
        // Two kana lines can be identical (災害 -> さいがい twice, once here and
        // once under the pitch contour). Saying which is which is the
        // difference between a duplicate and two facts.
        ImGui::SetItemTooltip("%s", ui::tr("card.inflected_reading.tip"));
    }

    // The hover card: the character with its KANJIDIC basics.
    if (hoveredKanjiCp != 0)
    {
        for (const auto &row : view.kanji)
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
            if (row.strokeCount > 0)
            {
                ImGui::TextDisabled("%s",
                                    ui::plural("card.kanji.strokes", static_cast<int64_t>(row.strokeCount)).c_str());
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
}

/// Save, Grammar, Relationships, Hear (spec 022, US3). An action that cannot
/// run here is not drawn. What an action found shows under the row, and
/// stays until the card moves to another word.
void drawActions(const View &view, State &state, const Sink &sink)
{
    const WordCardModel &cardModel = view.header;
    bool firstInRow = true;
    const float rowEnd = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    // Beside the item before when @p width still fits, else on a line of its
    // own: the row wraps rather than running off a narrow card.
    const auto nextInRow = [&firstInRow, rowEnd](float width)
    {
        if (!firstInRow && ImGui::GetItemRectMax().x + ImGui::GetStyle().ItemSpacing.x + width <= rowEnd)
        {
            ImGui::SameLine();
        }
        firstInRow = false;
    };
    const auto textWidth = [](const char *text) { return ImGui::CalcTextSize(text, nullptr, true).x; };
    const auto buttonWidth = [&textWidth](const char *label)
    { return textWidth(label) + ImGui::GetStyle().FramePadding.x * 2.0f; };
    ImGui::Spacing();
    for (const auto &action : view.actions)
    {
        if (!action.available && action.kind != KaiwaUI::CardAction::Kind::Hear)
        {
            continue;
        }
        switch (action.kind)
        {
        case KaiwaUI::CardAction::Kind::Save:
            nextInRow(view.saving  ? textWidth(ui::tr("card.action.saving"))
                      : view.saved ? textWidth(ui::tr("card.action.saved"))
                                   : buttonWidth(ui::label("card.action.save")));
            if (view.saving)
            {
                ImGui::TextDisabled("%s", ui::tr("card.action.saving"));
            }
            else if (view.saved)
            {
                ImGui::TextDisabled("%s", ui::tr("card.action.saved"));
                ImGui::SetItemTooltip("%s", ui::tr("card.action.saved.tip"));
            }
            else
            {
                if (ImGui::SmallButton(ui::label("card.action.save")))
                {
                    call(sink.save);
                }
                ImGui::SetItemTooltip("%s", ui::tr("card.action.save.tip"));
            }
            break;
        case KaiwaUI::CardAction::Kind::Grammar:
            nextInRow(buttonWidth(ui::label("card.action.grammar")));
            if (ImGui::SmallButton(ui::label("card.action.grammar")))
            {
                state.panel = state.panel == Panel::Grammar ? Panel::None : Panel::Grammar;
            }
            break;
        case KaiwaUI::CardAction::Kind::Relationships:
            nextInRow(buttonWidth(ui::label("card.action.relations")));
            if (ImGui::SmallButton(ui::label("card.action.relations")))
            {
                if (state.panel == Panel::Relationships)
                {
                    state.panel = Panel::None;
                }
                else
                {
                    // One query per press, from the search layer (research
                    // R9) - never per frame, and never in one.
                    if (sink.relationships)
                    {
                        sink.relationships();
                    }
                    state.panel = Panel::Relationships;
                }
            }
            break;
        case KaiwaUI::CardAction::Kind::Hear:
        {
            // A synthesiser, not a recording: a voice can say any word, with
            // no download and no network (US5).
            if (view.voices == Voices::Unknown)
            {
                // Not known yet. Saying nothing beats blocking to find out,
                // and beats claiming an answer we do not have.
                break;
            }
            nextInRow(action.available ? kaiwaSpeakerButtonWidth() : buttonWidth(ui::label("card.hear_it.setup")));
            if (action.available)
            {
                // A speaker, not words: what it does is in its tooltip. It
                // stays put while the voice speaks, greyed, so the row does
                // not jump.
                ImGui::BeginDisabled(view.speaking);
                if (kaiwaSpeakerButton("###card.hear_it"))
                {
                    call(sink.hear);
                }
                ImGui::EndDisabled();
                place(sink, "hear");
                ImGui::SetItemTooltip("%s\n%s",
                                      view.speaking ? ui::tr("card.hear_it.speaking") : ui::tr("card.hear_it"),
                                      ui::tr("card.hear_it.tip"));
            }
            else
            {
                // An explanation the reader cannot act on is where this used
                // to stop. The helper installs the voice.
                if (ImGui::SmallButton(ui::label("card.hear_it.setup")))
                {
                    call(sink.setupVoice);
                }
                call(sink.voicePopup);
            }
            break;
        }
        }
    }
    if (!view.saveMessage.empty())
    {
        ImGui::TextWrapped("%s", view.saveMessage.c_str());
    }
    if (state.panel == Panel::Grammar)
    {
        // The constructions the header already brackets, said in full: the
        // bracket's one-word label is a label, and this is the explanation
        // it stands for.
        for (const auto &span : cardModel.constructions)
        {
            const std::string pattern = KaiwaUI::cardUtf8Prefix(cardModel.surface, span.to)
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
    if (state.panel == Panel::Relationships && !view.relations)
    {
        ImGui::TextDisabled("%s", ui::tr("card.relations.loading"));
    }
    else if (state.panel == Panel::Relationships)
    {
        const RelationshipsView &relations = *view.relations;
        if (relations.sections.empty())
        {
            ImGui::TextDisabled("%s", ui::tr(relations.statementKey));
        }
        // Each word with its meaning: a list of homophones is only useful if
        // it says which one is "nine". Pointing at a word shows its reading;
        // clicking it opens its own card.
        std::string openWord;
        for (std::size_t s = 0; s < relations.sections.size(); ++s)
        {
            const auto &section = relations.sections[s];
            ImGui::TextDisabled("%s", ui::tr(section.labelKey));
            ImGui::Indent();
            for (std::size_t w = 0; w < section.words.size(); ++w)
            {
                const auto &related = section.words[w];
                // A stable ID per place in the panel: the word is the label,
                // and the same spelling can appear in two sections.
                const std::string id = related.word + "###related_" + std::to_string(s) + "_" + std::to_string(w);
                if (ImGui::Selectable(id.c_str(), false, ImGuiSelectableFlags_None,
                                      ImGui::CalcTextSize(related.word.c_str())))
                {
                    openWord = related.word;
                }
                if (ImGui::IsItemHovered())
                {
                    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
                    ImGui::SetTooltip("%s",
                                      related.reading.empty()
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
            // The card moves to that word, as a lookup of it: the snippet
            // changes, so the row and its panels reset.
            call(sink.openWord, openWord);
        }
    }
}

/// Below the headline: the dictionary form, its pitch, gloss, lookups and
/// the action row - or why there is none.
void drawSummary(const View &view, State &state, const Sink &sink)
{
    const WordCardModel &cardModel = view.header;
    if (view.loading)
    {
        ImGui::TextDisabled("%s", ui::tr("card.looking_up"));
        return;
    }
    if (!view.hasEntry && !cardModel.constructions.empty())
    {
        // A construction on its own (～てからでなければ): no dictionary has it,
        // and its pieces are not what was asked about. What it means is the
        // answer, as the Grammar panel would say it.
        for (const auto &span : cardModel.constructions)
        {
            ImGui::TextUnformatted((span.fullName.empty() ? span.label : span.fullName).c_str());
            if (!span.meaning.empty())
            {
                ImGui::TextWrapped("%s", span.meaning.c_str());
            }
        }
        return;
    }
    if (!view.hasEntry)
    {
        ImGui::TextDisabled("%s", ui::tr("card.no_entry"));
        return;
    }
    // Dictionary form + gloss, compact.
    if (!cardModel.dictionaryForm.empty() && cardModel.dictionaryForm != cardModel.surface)
    {
        ImGui::Spacing();
        ImGui::SetWindowFontScale(1.2f);
        ImGui::TextUnformatted(cardModel.dictionaryForm.c_str());
        ImGui::SetWindowFontScale(1.0f);
        ImGui::SetItemTooltip("%s", ui::tr("card.dictionary_form.tip"));
    }
    // Pitch accent on the dictionary reading (#338 Q2/#341): the contour
    // belongs to the lexeme, so it renders here and not on the conjugated
    // headline. Absent data simply draws nothing.
    if (!view.accents.empty() && !cardModel.dictionaryReading.empty())
    {
        const bool pointed = drawPitchReading(cardModel.dictionaryReading, view.accents, view.explainPitch);
        place(sink, "pitch");
        if (pointed)
        {
            call(sink.pitchPointed);
        }
    }
    // The reading in letters, under the kana (the learner's choice in
    // Settings; off by default).
    if (!view.romanizedReading.empty())
    {
        ImGui::TextDisabled("%s", view.romanizedReading.c_str());
    }
    if (!cardModel.gloss.empty())
    {
        ImGui::TextWrapped("%s", cardModel.gloss.c_str());
    }
    // When the dictionaries class the word differently, both, named
    // (spec 032 T050): 便利 is JMdict's na-adjective and UniDic's noun.
    if (!view.posJmdict.empty() && !view.posUnidic.empty())
    {
        ImGui::TextDisabled("%s", ui::fill("card.pos.both", {{"dictionary", ui::term("grammar.term.", view.posJmdict)},
                                                             {"splitting", ui::term("grammar.term.", view.posUnidic)}})
                                      .c_str());
        ImGui::SetItemTooltip("%s", ui::tr("card.pos.disagree_tip"));
    }
    // "5th lookup since Aug 2" - every lookup after the first is a moment
    // the word was met and not remembered. Silent on a first meeting.
    if (view.lookups > 1)
    {
        // A count, not an ordinal made in code ("5th"), and the date from
        // the system in the interface language (spec 024, research R10, R11).
        const std::string firstSeen = ui::shortDate(view.firstSeen);
        const int64_t n = view.lookups;
        ImGui::TextDisabled("%s", ui::plural("card.lookups", n, {{"date", firstSeen}}).c_str());
        ImGui::SetItemTooltip("%s", ui::fill("card.lookups.tip", {{"date", firstSeen}}).c_str());
    }
    drawActions(view, state, sink);
}

/// The word's conjugation table under its meanings (spec 032 T055): folded,
/// unless it marks the form looked up, which is drawn in the selection
/// colour and with a marker, so it does not rest on colour alone.
void drawConjugation(const View &view, const Entry &entry)
{
    if (view.conjugation.empty() || entry.id != view.conjugationEntry)
    {
        return;
    }
    // Open by itself when it marks a form the word was met in; the
    // dictionary form marked is the word looked up as written.
    const bool marks =
        std::ranges::any_of(view.conjugation.begin() + 1, view.conjugation.end(), &ConjugationRow::highlighted);
    ImGui::Spacing();
    const std::string title = std::string(ui::tr("card.conjugation.title")) + "###card.conjugation";
    if (!ImGui::CollapsingHeader(title.c_str(), marks ? ImGuiTreeNodeFlags_DefaultOpen : ImGuiTreeNodeFlags_None))
    {
        return;
    }
    if (!ImGui::BeginTable("##card.conjugation.rows", 2, ImGuiTableFlags_SizingFixedFit))
    {
        return;
    }
    for (const ConjugationRow &row : view.conjugation)
    {
        ImGui::TableNextRow();
        const std::string label = ui::term("grammar.term.", row.label);
        ImGui::TableNextColumn();
        if (row.highlighted)
        {
            ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg0, ImGui::GetColorU32(ImGuiCol_Header));
            ImGui::TextUnformatted(ui::fill("card.conjugation.marked", {{"label", label}}).c_str());
        }
        else
        {
            ImGui::TextDisabled("%s", label.c_str());
        }
        ImGui::TableNextColumn();
        ImGui::TextUnformatted(row.form.c_str());
    }
    ImGui::EndTable();
}

void drawWordPage(const View &view, State &state, const Sink &sink)
{
    // ONE entry at a time (#338 Q3): ranked direct-hit first (#337), so page
    // 1 is the entry the header summarised; the し-style pile-up of 30
    // homophones becomes a pager instead of a wall.
    const int32_t entryCount = static_cast<int32_t>(view.entries.size());
    if (entryCount == 0)
    {
        return;
    }
    if (state.entry >= entryCount)
    {
        state.entry = 0;
    }
    if (entryCount > 1)
    {
        if (ImGui::ArrowButton("##prev_entry", ImGuiDir_Left))
        {
            state.entry = (state.entry + entryCount - 1) % entryCount;
        }
        ImGui::SameLine();
        ImGui::TextUnformatted(ui::fill("card.entry_of", {{"index", ui::number(static_cast<int64_t>(state.entry) + 1)},
                                                          {"count", ui::number(static_cast<int64_t>(entryCount))}})
                                   .c_str());
        ImGui::SameLine();
        if (ImGui::ArrowButton("##next_entry", ImGuiDir_Right))
        {
            state.entry = (state.entry + 1) % entryCount;
        }
        ImGui::Separator();
    }

    const Entry &entry = view.entries[static_cast<std::size_t>(state.entry)];
    if (entry.kanji.empty())
    {
        std::unordered_set<std::string> seenReadings;
        std::string plainReadings;
        for (const auto &reading : entry.readings)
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
        // One line per distinct RENDERING, not per reading: over the scanned
        // form two readings can show the same ruby, and the card drew that
        // line twice (field report, 2026-09-25).
        int32_t readingLine = 0;
        for (const auto &line : KaiwaUI::cardReadingLines(entry.surface, entry.kanji.front(), entry.readings))
        {
            ImGui::PushID(readingLine++);
            drawFuriganaSegments(line, "reading");
            ImGui::PopID();
        }
    }
    // My words (spec 032 T062): a word kept here counts as known in every
    // example from then on. Pressed again, it leaves the list.
    const std::string myWords =
        std::string(ui::tr(entry.inMyWords ? "card.my_words.in" : "card.my_words.add")) + "###card.my_words";
    if (ImGui::SmallButton(myWords.c_str()))
    {
        call(sink.myWords, entry.id, !entry.inMyWords);
    }
    ImGui::SetItemTooltip("%s", ui::tr(entry.inMyWords ? "card.my_words.in_tip" : "card.my_words.add_tip"));
    ImGui::Separator();

    bool hasMeaning = false;
    std::unordered_set<std::string> seenMeanings;
    size_t meaningIndex = 0;
    for (const auto &meaning : entry.meanings)
    {
        if (!seenMeanings.insert(meaning).second)
        {
            continue;
        }
        hasMeaning = true;
        ++meaningIndex;
        ImGui::TextWrapped("%s", ui::fill("card.numbered", {{"index", ui::number(static_cast<int64_t>(meaningIndex))},
                                                            {"text", meaning}})
                                     .c_str());
    }
    if (!hasMeaning)
    {
        ImGui::TextDisabled("%s", ui::tr("card.no_meanings"));
    }
    drawConjugation(view, entry);
}

// [H] the pen's pace: 0.7 s along each stroke, a quarter second between
// strokes. Reopened by the owner's look at the card (spec 032 T041).
constexpr double kSecondsPerStroke = 0.7;
constexpr double kPauseBetweenStrokes = 0.25;

/// One frame of playback for @p count strokes (data-model.md transitions).
void advancePlayback(StrokePlayback &p, std::size_t count, double dt)
{
    if (!p.playing || count == 0)
    {
        return;
    }
    const double last = static_cast<double>(count);
    if (p.pause > 0.0)
    {
        p.pause -= dt;
        return;
    }
    const double before = p.strokesDone;
    p.strokesDone += dt / kSecondsPerStroke;
    if (p.strokesDone >= last)
    {
        p.strokesDone = last;
        p.playing = false;
        return;
    }
    // Crossing into the next stroke: rest the pen first.
    if (std::floor(p.strokesDone) > std::floor(before))
    {
        p.strokesDone = std::floor(p.strokesDone);
        p.pause = kPauseBetweenStrokes;
    }
}

/// Play/pause, back, forward and again, under a drawing of @p count strokes.
void drawPlaybackControls(StrokePlayback &p, std::size_t count)
{
    const double last = static_cast<double>(count);
    const bool finished = p.strokesDone < 0.0 || p.strokesDone >= last;
    if (ImGui::SmallButton(p.playing ? ui::label("card.kanji.pause") : ui::label("card.kanji.play")))
    {
        if (p.playing)
        {
            p.playing = false;
        }
        else
        {
            if (finished)
            {
                p.strokesDone = 0.0; // from the first stroke again
            }
            p.playing = true;
            p.pause = 0.0;
        }
    }
    ImGui::SameLine();
    if (ImGui::SmallButton(ui::label("card.kanji.step_back")))
    {
        const double at = p.strokesDone < 0.0 ? last : p.strokesDone;
        p.strokesDone = (std::max)(0.0, std::ceil(at) - 1.0);
        p.playing = false;
    }
    ImGui::SetItemTooltip("%s", ui::tr("card.kanji.step_back_tip"));
    ImGui::SameLine();
    if (ImGui::SmallButton(ui::label("card.kanji.step_forward")))
    {
        const double at = p.strokesDone < 0.0 ? last : p.strokesDone;
        p.strokesDone = (std::min)(last, std::floor(at) + 1.0);
        p.playing = false;
    }
    ImGui::SetItemTooltip("%s", ui::tr("card.kanji.step_forward_tip"));
    ImGui::SameLine();
    if (ImGui::SmallButton(ui::label("card.kanji.restart")))
    {
        p.strokesDone = 0.0;
        p.playing = true;
        p.pause = 0.0;
    }
}

/// The row's look-alikes, each a small drawing with the components that
/// tell them apart; pressing one opens its card (spec 032 T046). Nothing,
/// not even a heading, when there are none.
void drawLookAlikes(const KanjiRow &row, const Sink &sink)
{
    if (row.lookAlikes.empty())
    {
        return;
    }
    ImGui::TextDisabled("%s", ui::tr("card.kanji.look_alikes"));
    ImGui::SetItemTooltip("%s", ui::tr("card.kanji.look_alike_tip"));
    // [H] A drawing small enough for four or five in a row, in a cell wide
    // enough for its label, so the drawings line up whatever the labels say.
    constexpr float kSize = 40.0f;
    const float cell = kSize * 1.8f;
    const ImGuiStyle &style = ImGui::GetStyle();
    // PushFont scales what it is given; GetFontSize() is already scaled.
    const float labelBase = style.FontSizeBase * 0.8f;
    const float right = ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x;
    bool first = true;
    for (const LookAlikeView &look : row.lookAlikes)
    {
        if (!first && ImGui::GetItemRectMax().x + style.ItemSpacing.x + cell <= right)
        {
            ImGui::SameLine();
        }
        first = false;
        ImGui::BeginGroup();
        const ImVec2 at = ImGui::GetCursorScreenPos();
        const ImVec2 drawingAt(at.x + (cell - kSize) * 0.5f, at.y);
        ImGui::SetCursorScreenPos(drawingAt);
        if (look.strokes == nullptr || !KaiwaUI::drawKanjiStrokes(*look.strokes, kSize, /*showOrder=*/false))
        {
            ImGui::PushFont(nullptr, kSize * 0.8f);
            ImGui::TextUnformatted(look.literal.c_str());
            ImGui::PopFont();
        }
        ImGui::SetCursorScreenPos(drawingAt);
        const std::string id = "###card.kanji.look_alike." + look.literal;
        if (ImGui::InvisibleButton(id.c_str(), ImVec2(kSize, kSize)))
        {
            call(sink.openWord, look.literal);
        }
        ImGui::SetItemTooltip("%s", look.literal.c_str());
        // What tells them apart, the row's part first ("彳 → 扌").
        std::string parts;
        if (!look.onlyInRow.empty() && !look.onlyInThis.empty())
        {
            parts = ui::fill("card.kanji.look_alike_parts", {{"here", look.onlyInRow}, {"there", look.onlyInThis}});
        }
        else if (!look.onlyInThis.empty())
        {
            parts = ui::fill("card.kanji.look_alike_adds", {{"there", look.onlyInThis}});
        }
        else if (!look.onlyInRow.empty())
        {
            parts = ui::fill("card.kanji.look_alike_lacks", {{"here", look.onlyInRow}});
        }
        const float labelY = at.y + kSize + style.ItemInnerSpacing.y;
        if (!parts.empty())
        {
            ImGui::PushFont(nullptr, labelBase);
            const float width = ImGui::CalcTextSize(parts.c_str()).x;
            ImGui::SetCursorScreenPos(ImVec2(at.x + std::max(0.0f, (cell - width) * 0.5f), labelY));
            ImGui::TextDisabled("%s", parts.c_str());
            ImGui::PopFont();
        }
        // The cell's own extent, whatever was drawn in it.
        ImGui::SetCursorScreenPos(ImVec2(at.x, labelY + ImGui::GetTextLineHeight() * 0.8f));
        ImGui::Dummy(ImVec2(cell, 0.0f));
        ImGui::EndGroup();
    }
}

void drawKanjiPage(const View &view, State &state, const Sink &sink)
{
    // Stroke-order diagrams (#194) plus each character's KANJIDIC facts
    // (#338) - the same rows back the headline hover tooltip.
    bool anyDrawn = false;
    int32_t rowIndex = -1;
    for (const auto &row : view.kanji)
    {
        ++rowIndex;
        ImGui::PushID(static_cast<int32_t>(row.cp));
        // The drawing and, under it, its playback (spec 032 T041).
        StrokePlayback *playback = nullptr;
        if (row.strokes != nullptr && !row.strokes->empty())
        {
            playback = &state.playback[row.cp];
            advancePlayback(*playback, row.strokes->size(), static_cast<double>(ImGui::GetIO().DeltaTime));
        }
        ImGui::BeginGroup();
        const bool drewStrokes =
            playback != nullptr && KaiwaUI::drawKanjiStrokes(*row.strokes, 110.0f, true, playback->strokesDone);
        if (drewStrokes)
        {
            const std::string part = "strokes." + std::to_string(rowIndex);
            place(sink, part.c_str());
            const bool hovered = ImGui::IsItemHovered();
            if (hovered || view.zoomKanji == rowIndex)
            {
                const ImGuiViewport *viewport = ImGui::GetMainViewport();
                const ImVec2 withinMin = view.zoomWithinSet ? view.zoomWithinMin : viewport->WorkPos;
                const ImVec2 withinMax = view.zoomWithinSet ? view.zoomWithinMax
                                                            : ImVec2(viewport->WorkPos.x + viewport->WorkSize.x,
                                                                     viewport->WorkPos.y + viewport->WorkSize.y);
                KaiwaUI::drawKanjiZoom(*row.strokes, ImGui::GetItemRectMin(), withinMin, withinMax);
            }
            if (hovered)
            {
                call(sink.strokesPointed);
            }
            drawPlaybackControls(*playback, row.strokes->size());
        }
        else
        {
            // No stroke order for it: the character itself, large, so the
            // readings and meaning beside it say what they are of. Without it
            // the row was readings of nothing visible. Nothing to play, and
            // the page says so, not that the data is broken.
            const std::string glyph = utf8Of(row.cp);
            ImGui::PushFont(nullptr, 64.0f);
            ImGui::TextUnformatted(glyph.c_str());
            ImGui::PopFont();
            ImGui::TextDisabled("%s", ui::tr("card.kanji.no_stroke_order"));
        }
        ImGui::EndGroup();
        // Strokes or the glyph: either way the row now shows its character.
        anyDrawn = true;
        const bool hasFacts = !row.kun.empty() || !row.on.empty() || !row.meanings.empty();
        if (hasFacts)
        {
            ImGui::SameLine();
            ImGui::BeginGroup();
            // Kun readings plain, on readings grey (in katakana, as KANJIDIC
            // writes them). No hover text: the owner wants the readings
            // shown, not explained (2026-09-29).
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
            if (row.strokeCount > 0)
            {
                ImGui::TextDisabled("%s",
                                    ui::plural("card.kanji.strokes", static_cast<int64_t>(row.strokeCount)).c_str());
                ImGui::SetItemTooltip("%s", ui::tr("card.kanji.strokes.tip"));
            }
            ImGui::EndGroup();
        }
        drawLookAlikes(row, sink);
        ImGui::Separator();
        ImGui::PopID();
    }
    if (!anyDrawn)
    {
        ImGui::TextDisabled("%s", ui::tr("card.kanji.no_strokes"));
    }
}

void drawExamplesPage(const View &view, const Sink &sink)
{
    if (view.exampleWordsPending && sink.exampleWords)
    {
        sink.exampleWords();
    }
    bool hasExamples = false;
    bool needsSeparator = false;
    std::string openExampleWord;
    // i+1 first (spec 032 T061): the order is the owner's, the switch here.
    bool iPlusOne = view.iPlusOne;
    const std::string switchLabel = std::string(ui::tr("card.examples.i_plus_one")) + "###card.examples.i_plus_one";
    if (ImGui::Checkbox(switchLabel.c_str(), &iPlusOne))
    {
        call(sink.iPlusOneChanged, iPlusOne);
    }
    ImGui::SetItemTooltip("%s", ui::tr("card.examples.i_plus_one_tip"));
    if (view.iPlusOne && view.knownWordsEmpty)
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", ui::tr("card.examples.no_known_words"));
        ImGui::PopTextWrapPos();
    }
    // What the underlines say, one hover away from saying it.
    const bool marked = std::ranges::any_of(
        view.entries,
        [](const Entry &entry)
        {
            return std::ranges::any_of(entry.examples, [](const auto &example)
                                       { return std::ranges::any_of(example.tokens, &ExampleToken::counted); });
        });
    if (marked)
    {
        ImGui::PushTextWrapPos(0.0f);
        ImGui::TextDisabled("%s", ui::tr("card.examples.legend"));
        ImGui::PopTextWrapPos();
        ImGui::SetItemTooltip("%s", ui::tr("card.examples.known_tip"));
    }
    for (const auto &entry : view.entries)
    {
        const auto &examples = entry.examples;
        if (examples.empty())
        {
            continue;
        }
        hasExamples = true;
        if (view.entries.size() > 1)
        {
            if (needsSeparator)
            {
                ImGui::Separator();
            }
            // The entry's own headword with its reading and first meaning,
            // not its number: "Entry 1869690" told the reader nothing (field
            // report, 2026-09-25).
            if (!entry.kanji.empty() && !entry.readings.empty())
            {
                drawFuriganaRun(entry.kanji.front(), entry.readings.front());
            }
            else if (!entry.kanji.empty() || !entry.readings.empty())
            {
                ImGui::TextUnformatted((entry.kanji.empty() ? entry.readings.front() : entry.kanji.front()).c_str());
            }
            if (!entry.meanings.empty())
            {
                ImGui::SameLine();
                ImGui::TextDisabled("%s", entry.meanings.front().c_str());
            }
            needsSeparator = true;
        }
        ImGui::PushID(static_cast<int32_t>(entry.id));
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
        // As with a related word: the card moves to it, as a lookup of it,
        // so the row and its panels reset.
        call(sink.openWord, openExampleWord);
    }
}

} // namespace

/// Inside each of the card's panels, as inside a kaiwaBeginCard card.
constexpr ImVec2 kPanelPadding(16.0f, 14.0f);

void drawBody(const View &view, State &state, const Sink &sink)
{
    RECORD_CALL();
    // A new word starts at its top-ranked entry, with its panels closed. The
    // pager also waits at the top while the entry is still on its way.
    if (state.stateFor != view.snippet || (view.loading && !view.hasEntry))
    {
        state.entry = 0;
    }
    if (state.stateFor != view.snippet)
    {
        state.stateFor = view.snippet;
        state.panel = Panel::None;
    }

    // Measure the header's actual content and reuse that height on the next
    // frame.  A fixed 58% split left a conspicuous empty slab beneath short
    // words and stole most of a small window from the meanings.  The floor
    // avoids the clipped-auto-size trap; the ceiling leaves a useful content
    // pane and gives unusually long headers their own scrollbar.
    const float availableHeight = ImGui::GetContentRegionAvail().y;
    const float headerCeiling = (std::max)(96.0f, availableHeight - 128.0f);
    const float headerHeight = (std::max)(96.0f, (std::min)(state.headerHeight, headerCeiling));
    // The panels are surfaces of their own, so they are padded as kaiwaBeginCard
    // pads one: an unbordered child has no padding, and put the text flush on
    // the panel's edge (field report, 2026-10-05).
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, kPanelPadding);
    ImGui::BeginChild("##card_header", ImVec2(0.0f, headerHeight), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();

    // The card, per the #338 mockup: the scanned word, large, with its
    // grammar traced ON the word, the reading of the form on screen, the
    // dictionary form with its first gloss, then Word | Kanji | Examples.
    // Span arithmetic lives in word_card_model.cc (unit-tested); this only
    // measures pixels and draws lines.
    drawHeadline(view);
    drawSummary(view, state, sink);

    state.headerHeight = (std::max)(96.0f, ImGui::GetCursorPosY() + kPanelPadding.y);
    ImGui::EndChild(); // ##card_header

    ImGui::Spacing();

    // The navigation is a fixed right-hand rail.  It does not consume a row
    // of the short window and remains visible while the content pane scrolls.
    if (!view.hasEntry)
    {
        return;
    }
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
    const auto tab = [&state, &sink, tabWidth](const char *key, Page page, const char *part)
    {
        if (ImGui::Selectable(ui::label(key), state.page == page, ImGuiSelectableFlags_None, ImVec2(tabWidth, 0.0f)))
        {
            state.page = page;
            call(sink.pageOpened, page);
        }
        place(sink, part);
    };
    tab("card.tab.word", Page::Word, "tab.word");
    tab("card.tab.kanji", Page::Kanji, "tab.kanji");
    tab("card.tab.examples", Page::Examples, "tab.examples");
    ImGui::PopID();
    ImGui::EndGroup();

    const ImVec2 windowPos = ImGui::GetWindowPos();
    const ImVec2 separatorTop(windowPos.x + pageOrigin.x + contentWidth + railGap * 0.5f, windowPos.y + pageOrigin.y);
    ImGui::GetWindowDrawList()->AddLine(separatorTop, ImVec2(separatorTop.x, separatorTop.y + pageAvail.y),
                                        ImGui::GetColorU32(ImGuiCol_Separator));

    ImGui::SetCursorPos(pageOrigin);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, kPanelPadding);
    ImGui::BeginChild("##card_page_content", ImVec2(contentWidth, pageAvail.y), ImGuiChildFlags_AlwaysUseWindowPadding);
    ImGui::PopStyleVar();
    switch (state.page)
    {
    case Page::Word:
        drawWordPage(view, state, sink);
        break;
    case Page::Kanji:
        drawKanjiPage(view, state, sink);
        break;
    case Page::Examples:
        drawExamplesPage(view, sink);
        break;
    }
    ImGui::EndChild();
}

} // namespace KaiwaUI::Card
