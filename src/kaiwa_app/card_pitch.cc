/**
 * @file card_pitch.cc
 * @brief The word card's pitch accent (#341; spec 031 T012). See the header.
 */

#include "card_pitch.hh"

#include "imgui.h"
#include "ui_text.hh"

#include <cstdint>
#include <algorithm>

namespace ui = KaiwaUI::Text;

namespace KaiwaUI::Card
{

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
void drawPitchDiagram(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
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
void drawPitchTooltip(const std::vector<std::string> &morae, const std::vector<Nihongo::MoraPitch> &pitches,
                      const std::vector<int32_t> &accents)
{
    const int32_t accent = accents.front();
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
bool drawPitchReading(const std::string &kana, const std::vector<int32_t> &accents, bool explain)
{
    const auto morae = Nihongo::getKanaMorae(kana);
    const auto pitches = Nihongo::getMoraPitches(accents.front(), morae.size());
    if (pitches.empty())
    {
        return false;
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

    const bool hovered = ImGui::IsItemHovered();
    if (hovered)
    {
        drawPitchTooltip(morae, pitches, accents);
    }
    else if (explain)
    {
        // Under the line, where a hover's would open near the pointer.
        ImGui::SetNextWindowPos(ImVec2(ImGui::GetItemRectMin().x, ImGui::GetItemRectMax().y + 4.0f));
        drawPitchTooltip(morae, pitches, accents);
    }
    return hovered;
}

} // namespace KaiwaUI::Card
