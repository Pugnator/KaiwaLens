/// @file reading_strip_window.cc
/// @brief Measuring and blitting the reading strip (spec 022, T016 + T026).

#include "reading_strip_window.hh"
#include "host_window.hh"
#include "settings/manager.hh"
#include "metrics/profiler.hh"
#include "popup_text.hh"
#include "kaiwa/platform/overlay.hh"
#include <GLFW/glfw3.h>
#include "jtext/jtext_widget.hh"

#include "furigana_layout.hh"
#include "kaiwa_theme.hh"
#include "ui_text.hh"

#include "imgui.h"
#include "nihongo/furigana.hh"

#include <cfloat>
#include <cstdint>
#include <algorithm>
#include <string>
#include <vector>

namespace KaiwaUI::Strip
{

void presentHost(GLFWwindow *window, const Rect &rect)
{
    RECORD_CALL();
    Kaiwa::Platform::Overlay::setNoActivate(window, true);
    glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
    glfwSetWindowPos(window, static_cast<int32_t>(rect.x), static_cast<int32_t>(rect.y));
    glfwSetWindowSize(window, std::max(1, static_cast<int32_t>(rect.w)), std::max(1, static_cast<int32_t>(rect.h)));
    glfwSetWindowOpacity(window, 0.96f);
    // Selection hides the native window; opacity alone cannot show it.
    // Place it first so the full-screen capture surface never flashes.
    if (glfwGetWindowAttrib(window, GLFW_VISIBLE) == GLFW_FALSE)
    {
        Kaiwa::Platform::Overlay::show(window);
    }
}

bool sourceReadingsExcludedFromCapture(GLFWwindow *window)
{
    RECORD_CALL();
    const bool excluded = !Settings::SettingsManager::get().getBool("strip.record_helpers", false);
    const bool applied = Kaiwa::Platform::Overlay::excludeFromCapture(window, excluded);
    return excluded && applied;
}

ReadingAppearance sourceReadingAppearance()
{
    RECORD_CALL();
    const auto &settings = Settings::SettingsManager::get();
    const auto rgb = static_cast<std::uint32_t>(settings.getInt("strip.reading_color", 0xffffff));
    ReadingAppearance appearance;
    appearance.color = IM_COL32((rgb >> 16) & 255, (rgb >> 8) & 255, rgb & 255, 255);
    appearance.sizePercent = std::clamp(settings.getFloat("strip.reading_size_percent", 50.0f), 25.0f, 150.0f);
    appearance.autoContrast = settings.getBool("strip.reading_auto_contrast", true);
    appearance.below = settings.getString("strip.reading_position", "above") == "below";
    appearance.offsetX = settings.getFloat("strip.reading_offset_x", 0);
    appearance.offsetY = settings.getFloat("strip.reading_offset_y", 0);
    appearance.meanings = settings.getBool("strip.meanings", false);
    appearance.meaningBelow = settings.getString("strip.meaning_position", "below") == "below";
    const auto meaningRgb = static_cast<std::uint32_t>(settings.getInt("strip.meaning_color", 0xffffff));
    appearance.meaningColor = IM_COL32((meaningRgb >> 16) & 255, (meaningRgb >> 8) & 255, meaningRgb & 255, 255);
    appearance.meaningSizePercent = std::clamp(settings.getFloat("strip.meaning_size_percent", 35), 25.0f, 150.0f);
    appearance.meaningOffsetX = settings.getFloat("strip.meaning_offset_x", 0);
    appearance.meaningOffsetY = settings.getFloat("strip.meaning_offset_y", 0);
    appearance.hover = settings.getBool("strip.hover_info", true);
    return appearance;
}

std::vector<SourceReading> sourceReadings(const Line &line, const std::vector<SourceLine> &sources)
{
    RECORD_CALL();
    std::vector<SourceReading> readings;
    for (const Token &token : line.tokens)
    {
        if (!token.annotations)
        {
            continue; // the worker has not prepared this line
        }
        std::size_t begin = token.beginCp;
        for (const auto &segment : *token.annotations)
        {
            const auto end = begin + static_cast<std::size_t>(PopupText::utf8CharCount(segment.text.c_str()));
            if (!segment.furigana.empty())
            {
                for (std::size_t index = 0; index < sources.size(); ++index)
                {
                    const SourceLine &source = sources[index];
                    if (source.endCp <= source.beginCp || begin < source.beginCp || end > source.endCp)
                    {
                        continue;
                    }
                    const float length = static_cast<float>(source.endCp - source.beginCp);
                    const float from = static_cast<float>(begin - source.beginCp) / length;
                    const float extent = static_cast<float>(end - begin) / length;
                    Rect anchor = source.box;
                    if (source.vertical)
                    {
                        anchor.y += from * source.box.h;
                        anchor.h *= extent;
                    }
                    else
                    {
                        anchor.x += from * source.box.w;
                        anchor.w *= extent;
                    }
                    readings.push_back({segment.furigana, anchor, source.vertical, index});
                    break;
                }
            }
            begin = end;
        }
    }
    return readings;
}

std::vector<SourceWord> sourceWords(const Line &line, const std::vector<SourceLine> &sources)
{
    RECORD_CALL();
    std::vector<SourceWord> words;
    for (std::size_t i = 0; i < line.tokens.size(); ++i)
    {
        const auto &token = line.tokens[i];
        const auto end =
            token.endCp > token.beginCp
                ? token.endCp
                : token.beginCp + static_cast<std::size_t>(PopupText::utf8CharCount(token.surface.c_str()));
        for (const auto &source : sources)
        {
            const auto begin = std::max(token.beginCp, source.beginCp);
            const auto stop = std::min(end, source.endCp);
            if (stop <= begin || source.endCp <= source.beginCp)
            {
                continue;
            }
            const float length = static_cast<float>(source.endCp - source.beginCp);
            const float offset = static_cast<float>(begin - source.beginCp) / length;
            const float extent = static_cast<float>(stop - begin) / length;
            Rect anchor = source.box;
            if (source.vertical)
            {
                anchor.y += offset * anchor.h;
                anchor.h *= extent;
            }
            else
            {
                anchor.x += offset * anchor.w;
                anchor.w *= extent;
            }
            words.push_back({i, anchor, source.vertical});
        }
    }
    return words;
}

namespace
{
/// @p text at @p size in at most @p maxLines lines of @p width, the last
/// ending in "…" when the text goes on. Never smaller than asked: a meaning
/// shrunk to its word's width was unreadable ("several long cylindrical
/// objects" under 数本, 2026-10-13).
std::vector<std::string> meaningLines(ImFont *font, float size, float width, const std::string &text,
                                      std::size_t maxLines)
{
    std::vector<std::string> lines;
    const char *at = text.c_str();
    const char *const end = at + text.size();
    while (at < end && lines.size() < maxLines)
    {
        const char *brk = font->CalcWordWrapPosition(size, at, end, width);
        if (brk <= at)
        {
            // One glyph wider than the column: it goes on a line anyway.
            brk = at + 1;
            while (brk < end && (static_cast<unsigned char>(*brk) & 0xC0) == 0x80)
            {
                ++brk;
            }
        }
        lines.emplace_back(at, brk);
        at = brk;
        while (at < end && (*at == ' ' || *at == '\n'))
        {
            ++at;
        }
    }
    if (at < end && !lines.empty())
    {
        const std::string ellipsis = "\xE2\x80\xA6"; // …
        std::string &last = lines.back();
        while (!last.empty() && font->CalcTextSizeA(size, FLT_MAX, 0, (last + ellipsis).c_str()).x > width)
        {
            unsigned char dropped = 0;
            do
            {
                dropped = static_cast<unsigned char>(last.back());
                last.pop_back();
            } while (!last.empty() && (dropped & 0xC0) == 0x80);
        }
        while (!last.empty() && last.back() == ' ')
        {
            last.pop_back();
        }
        last += ellipsis;
    }
    return lines;
}
} // namespace

std::size_t drawSourceMeanings(const Line &line, const std::vector<SourceLine> &sources, float originX, float originY,
                               const ReadingAppearance &appearance)
{
    RECORD_CALL();
    if (!appearance.meanings)
    {
        return 0;
    }
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    const auto rgba = ImGui::ColorConvertU32ToFloat4(appearance.meaningColor);
    const auto outline = rgba.x * 0.299f + rgba.y * 0.587f + rgba.z * 0.114f < 0.5f ? IM_COL32(255, 255, 255, 255)
                                                                                    : IM_COL32(0, 0, 0, 255);
    std::size_t count = 0;
    for (const auto &word : sourceWords(line, sources))
    {
        const auto &token = line.tokens[word.token];
        const auto &meaning = token.inlineMeaning ? *token.inlineMeaning : token.meaning;
        if (meaning.empty())
        {
            continue;
        }
        const auto &anchor = word.anchor;
        // The size the learner chose, always. A meaning wider than its word
        // wraps under it, two lines at most, rather than shrinking to fit.
        const float size =
            std::max(8.0f, (word.vertical ? anchor.w : anchor.h) * appearance.meaningSizePercent / 100.0f);
        const float wrap = word.vertical ? anchor.w * 3.0f : anchor.w;
        if (wrap <= 0)
        {
            continue;
        }
        const std::vector<std::string> lines = meaningLines(font, size, wrap, meaning, 2);
        const float height = size * static_cast<float>(lines.size());
        // Stack meanings outside readings when both helpers use the same side.
        const float readingMargin = appearance.meaningBelow == appearance.below
                                        ? (word.vertical ? anchor.w : anchor.h) * appearance.sizePercent / 100.0f + 4.0f
                                        : 0;
        ImVec2 pos;
        if (word.vertical)
        {
            pos = ImVec2((appearance.meaningBelow ? anchor.x - wrap - 2.0f - readingMargin
                                                  : anchor.x + anchor.w + 2.0f + readingMargin) -
                             originX,
                         anchor.y + (anchor.h - height) * 0.5f - originY);
        }
        else
        {
            pos = ImVec2(anchor.x - originX, (appearance.meaningBelow ? anchor.y + anchor.h + 2.0f + readingMargin
                                                                      : anchor.y - height - 2.0f - readingMargin) -
                                                 originY);
        }
        pos.x += appearance.meaningOffsetX;
        pos.y += appearance.meaningOffsetY;
        draw->PushClipRect(ImVec2(pos.x - 1, pos.y - 1), ImVec2(pos.x + wrap + 1, pos.y + height + 1), true);
        for (std::size_t row = 0; row < lines.size(); ++row)
        {
            const ImVec2 at(pos.x, pos.y + size * static_cast<float>(row));
            if (appearance.autoContrast)
            {
                for (const ImVec2 offset : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
                {
                    draw->AddText(font, size, ImVec2(at.x + offset.x, at.y + offset.y), outline, lines[row].c_str(),
                                  nullptr, 0);
                }
            }
            draw->AddText(font, size, at, appearance.meaningColor, lines[row].c_str(), nullptr, 0);
        }
        draw->PopClipRect();
        ++count;
    }
    return count;
}

SourceInteraction drawSourceWordInfo(const Line &line, const std::vector<SourceLine> &sources, float originX,
                                     float originY, const ReadingAppearance &appearance)
{
    RECORD_CALL();
    static int tokenIndex = -1;
    static std::string shownLine;
    static double since = 0;
    static Rect previousInfo;
    static Rect shownAnchor;
    SourceInteraction result;
    if (!appearance.hover)
    {
        tokenIndex = -1;
        previousInfo = {};
        return result;
    }
    if (shownLine != line.text)
    {
        tokenIndex = -1;
        previousInfo = {};
        shownLine = line.text;
    }
    const auto contains = [](const Rect &rect, const ImVec2 &point)
    {
        return rect.w > 0 && rect.h > 0 && point.x >= rect.x && point.x <= rect.x + rect.w && point.y >= rect.y &&
               point.y <= rect.y + rect.h;
    };
    const auto words = sourceWords(line, sources);
    const auto mouse = ImGui::GetIO().MousePos;
    int hovered = -1;
    Rect anchor;
    // Once shown, the preview owns the pointer over itself and the route
    // from its source word. Testing the source words first let text beneath
    // the preview replace it just as the learner reached its button.
    Rect route = previousInfo;
    if (previousInfo.w > 0 && shownAnchor.w > 0)
    {
        route.x = std::min(previousInfo.x, shownAnchor.x);
        route.w = std::max(previousInfo.x + previousInfo.w, shownAnchor.x + shownAnchor.w) - route.x;
        route.y = shownAnchor.y + shownAnchor.h;
        route.h = previousInfo.y - route.y;
    }
    if (contains(previousInfo, mouse) || contains(route, mouse))
    {
        hovered = tokenIndex;
        anchor = shownAnchor;
    }
    else
    {
        for (const auto &word : words)
        {
            Rect local = word.anchor;
            local.x -= originX;
            local.y -= originY;
            if (contains(local, mouse))
            {
                hovered = static_cast<int>(word.token);
                anchor = local;
                break;
            }
        }
    }
    if (hovered != tokenIndex)
    {
        tokenIndex = hovered;
        since = ImGui::GetTime();
        previousInfo = {};
        shownAnchor = {};
    }
    if (tokenIndex < 0 || tokenIndex >= static_cast<int>(line.tokens.size()))
    {
        return result;
    }
    result.token = tokenIndex;
    const double delay =
        static_cast<double>(Settings::SettingsManager::get().getFloat("strip.hover_delay_ms", 350)) / 1000.0;
    if (ImGui::GetTime() - since < delay)
    {
        return result;
    }
    if (anchor.w <= 0)
    {
        for (const auto &word : words)
        {
            if (static_cast<int>(word.token) == tokenIndex)
            {
                anchor = word.anchor;
                anchor.x -= originX;
                anchor.y -= originY;
                break;
            }
        }
    }
    const auto &token = line.tokens[static_cast<std::size_t>(tokenIndex)];
    // OCR geometry can shift between reads. Keep an open preview where the
    // learner first found it, rather than moving its button under the pointer.
    if (previousInfo.w <= 0)
    {
        shownAnchor = anchor;
    }
    const ImVec2 position =
        previousInfo.w > 0 ? ImVec2(previousInfo.x, previousInfo.y) : ImVec2(anchor.x, anchor.y + anchor.h + 2.0f);
    ImGui::SetNextWindowPos(position, ImGuiCond_Always);
    ImGui::SetNextWindowSizeConstraints(ImVec2(180, 0), ImVec2(360, 240));
    const auto flags = ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDecoration |
                       ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                       ImGuiWindowFlags_NoNavFocus;
    if (ImGui::Begin("##WatchWordInfo", nullptr, flags))
    {
        ImGui::TextUnformatted(token.surface.c_str());
        if (!token.dictionaryForm.empty() && token.dictionaryForm != token.surface)
        {
            ImGui::TextUnformatted(token.dictionaryForm.c_str());
        }
        if (!token.reading.empty())
        {
            ImGui::TextUnformatted(token.reading.c_str());
        }
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + 320.0f);
        ImGui::TextUnformatted(token.meaning.empty() ? KaiwaUI::Text::tr("settings.strip.hover.no_meaning")
                                                     : token.meaning.c_str());
        ImGui::PopTextWrapPos();
        if (ImGui::Button(KaiwaUI::Text::label("settings.strip.hover.open_card")))
        {
            result.openCard = true;
        }
        const auto buttonMin = ImGui::GetItemRectMin();
        const auto buttonMax = ImGui::GetItemRectMax();
        result.cardButton = {buttonMin.x, buttonMin.y, buttonMax.x - buttonMin.x, buttonMax.y - buttonMin.y};
        const auto pos = ImGui::GetWindowPos();
        const auto size = ImGui::GetWindowSize();
        previousInfo = {pos.x, pos.y, size.x, size.y};
        result.input = previousInfo;
    }
    ImGui::End();
    return result;
}

std::size_t presentSourceReadings(KaiwaUI::HostWindow &host, const Line &line, const std::vector<SourceLine> &sources,
                                  const Rect &bounds, const ReadingAppearance &appearance,
                                  Kaiwa::Platform::Image *capture, SourceInteraction *interaction)
{
    RECORD_CALL();
    if (capture != nullptr)
    {
        *capture = {};
    }
    if (sourceWords(line, sources).empty() ||
        (sourceReadings(line, sources).empty() && !appearance.meanings && !appearance.hover) || !host.create())
    {
        host.hide();
        return 0;
    }
    host.place(static_cast<int32_t>(bounds.x), static_cast<int32_t>(bounds.y), static_cast<int32_t>(bounds.w),
               static_cast<int32_t>(bounds.h));
    sourceReadingsExcludedFromCapture(host.window());
    host.show();
    host.followPointer();
    std::size_t count = 0;
    host.frame(
        [&]
        {
            count = drawAboveSubtitles(line, sources, bounds.x, bounds.y, appearance);
            count += drawSourceMeanings(line, sources, bounds.x, bounds.y, appearance);
            const auto hovered = drawSourceWordInfo(line, sources, bounds.x, bounds.y, appearance);
            if (interaction)
            {
                *interaction = hovered;
            }
            std::vector<Kaiwa::Platform::Rect> input;
            if (hovered.input.w > 0 && hovered.input.h > 0)
            {
                input.push_back({static_cast<int32_t>(hovered.input.x), static_cast<int32_t>(hovered.input.y),
                                 static_cast<int32_t>(hovered.input.w), static_cast<int32_t>(hovered.input.h)});
            }
            host.setInputRegion(input);
            host.followPointer();
        },
        ImVec4(0, 0, 0, 0), capture);
    return count;
}

std::size_t drawAboveSubtitles(const Line &line, const std::vector<SourceLine> &sources, float originX, float originY,
                               const ReadingAppearance &appearance)
{
    RECORD_CALL();
    const auto readings = sourceReadings(line, sources);
    ImDrawList *draw = ImGui::GetForegroundDrawList();
    ImFont *font = ImGui::GetFont();
    const ImVec4 rgba = ImGui::ColorConvertU32ToFloat4(appearance.color);
    const float brightness = rgba.x * 0.299f + rgba.y * 0.587f + rgba.z * 0.114f;
    const auto outline = brightness < 0.5f ? IM_COL32(255, 255, 255, 255) : IM_COL32(0, 0, 0, 255);
    std::vector<float> sizes;
    for (const SourceLine &source : sources)
    {
        sizes.push_back(std::max(8.0f, (source.vertical ? source.box.w : source.box.h) *
                                           std::clamp(appearance.sizePercent, 25.0f, 150.0f) / 100.0f));
    }
    // The size the learner chose, the same for every reading of every line:
    // a reading is never shrunk to fit its word (one long reading used to make
    // every reading of its line small, and the next subtitle's large). Readings
    // that would touch are spread apart along the line instead, each as near
    // its own word as the others allow.
    std::vector<float> along(readings.size(), 0.0f); // where each starts, along its line
    {
        std::vector<std::size_t> order(readings.size());
        for (std::size_t i = 0; i < order.size(); ++i)
        {
            order[i] = i;
        }
        const auto idealOf = [&](std::size_t i)
        {
            const SourceReading &reading = readings[i];
            const ImVec2 ink = font->CalcTextSizeA(sizes[reading.sourceIndex], FLT_MAX, 0.0f, reading.text.c_str());
            return reading.vertical ? reading.anchor.y + (reading.anchor.h - ink.y) * 0.5f
                                    : reading.anchor.x + (reading.anchor.w - ink.x) * 0.5f;
        };
        const auto lengthOf = [&](std::size_t i)
        {
            const SourceReading &reading = readings[i];
            const ImVec2 ink = font->CalcTextSizeA(sizes[reading.sourceIndex], FLT_MAX, 0.0f, reading.text.c_str());
            return reading.vertical ? ink.y : ink.x;
        };
        std::stable_sort(order.begin(), order.end(),
                         [&](std::size_t a, std::size_t b)
                         {
                             if (readings[a].sourceIndex != readings[b].sourceIndex)
                             {
                                 return readings[a].sourceIndex < readings[b].sourceIndex;
                             }
                             return idealOf(a) < idealOf(b);
                         });
        struct Cluster
        {
            std::size_t first = 0; ///< index into order
            std::size_t count = 0;
            float start = 0.0f;
            float length = 0.0f;
        };
        std::vector<Cluster> clusters;
        const auto place = [&](Cluster &cluster)
        {
            // The start that moves its readings the least from where they would sit alone.
            float offset = 0.0f;
            float sum = 0.0f;
            for (std::size_t k = 0; k < cluster.count; ++k)
            {
                const std::size_t i = order[cluster.first + k];
                sum += idealOf(i) - offset;
                offset += lengthOf(i) + sizes[readings[i].sourceIndex] * 0.2f;
            }
            cluster.start = sum / static_cast<float>(cluster.count);
            cluster.length = offset;
        };
        for (std::size_t k = 0; k < order.size(); ++k)
        {
            const bool newLine = k == 0 || readings[order[k]].sourceIndex != readings[order[k - 1]].sourceIndex;
            if (newLine)
            {
                clusters.clear();
            }
            Cluster cluster{k, 1, 0.0f, 0.0f};
            place(cluster);
            while (!clusters.empty() && clusters.back().start + clusters.back().length > cluster.start &&
                   clusters.back().first + clusters.back().count == cluster.first)
            {
                Cluster merged{clusters.back().first, clusters.back().count + cluster.count, 0.0f, 0.0f};
                clusters.pop_back();
                place(merged);
                cluster = merged;
            }
            clusters.push_back(cluster);
            // Positions of the readings of this line so far.
            for (const Cluster &placed : clusters)
            {
                float offset = 0.0f;
                for (std::size_t j = 0; j < placed.count; ++j)
                {
                    const std::size_t i = order[placed.first + j];
                    along[i] = placed.start + offset;
                    offset += lengthOf(i) + sizes[readings[i].sourceIndex] * 0.2f;
                }
            }
        }
    }
    for (std::size_t index = 0; index < readings.size(); ++index)
    {
        const SourceReading &reading = readings[index];
        const float size = sizes[reading.sourceIndex];
        const ImVec2 ink = font->CalcTextSizeA(size, FLT_MAX, 0.0f, reading.text.c_str());
        const ImVec2 pos = reading.vertical ? ImVec2((appearance.below ? reading.anchor.x - ink.x - 2.0f
                                                                       : reading.anchor.x + reading.anchor.w + 2.0f) -
                                                         originX + appearance.offsetX,
                                                     along[index] - originY + appearance.offsetY)
                                            : ImVec2(along[index] - originX + appearance.offsetX,
                                                     (appearance.below ? reading.anchor.y + reading.anchor.h + 2.0f
                                                                       : reading.anchor.y - ink.y - 2.0f) -
                                                         originY + appearance.offsetY);
        // Opposite outline ink preserves contrast on changing video backgrounds.
        if (appearance.autoContrast)
        {
            for (const ImVec2 offset : {ImVec2(-1, 0), ImVec2(1, 0), ImVec2(0, -1), ImVec2(0, 1)})
            {
                draw->AddText(font, size, ImVec2(pos.x + offset.x, pos.y + offset.y), outline, reading.text.c_str());
            }
        }
        draw->AddText(font, size, pos, appearance.color, reading.text.c_str());
    }
    return readings.size();
}

namespace
{

/// Ruby at half the base size, the same ratio the word card uses. Shared so
/// the two surfaces do not drift into two conventions for the same thing.
constexpr float kRubyScale = 0.5f;
constexpr float kLineGap = 1.0f;
/// Space between one word and the next. Wider than an ordinary space
/// because each word is a two-line ruby run, and runs that touch read as
/// one long word.
constexpr float kTokenGap = 10.0f;
/// Breathing room inside the host window.
constexpr float kPadX = 12.0f;
constexpr float kPadY = 8.0f;
/// Between the word rows and the translation beneath them.
constexpr float kTranslationGap = 4.0f;

Line g_line;
bool g_hasLine = false;
std::string g_note;
float g_lastWordSize = 0.0f;

/// How tall this font's ink is per unit of its size: 字's ink at a size large
/// enough to measure well, divided by that size. From the font itself, so a
/// change of font changes it (spec 036 FR-003).
float inkPerSize()
{
    static float cached = 0.0f;
    if (cached <= 0.0f)
    {
        constexpr float kProbe = 100.0f;
        ImFont *font = ImGui::GetFont();
        if (font != nullptr)
        {
            if (ImFontBaked *baked = font->GetFontBaked(kProbe))
            {
                if (const ImFontGlyph *glyph = baked->FindGlyph(static_cast<ImWchar>(0x5B57)))
                {
                    cached = (glyph->Y1 - glyph->Y0) / kProbe;
                }
            }
        }
    }
    return cached;
}

/// The strip's words at the source's size (spec 036): pushed around both
/// the measuring and the drawing, so the two agree. Everything the strip
/// sizes from the font - the words, their ruby, the translation, the
/// legend - follows.
class SourceSize
{
  public:
    explicit SourceSize(const Line &line)
    {
        const float current = ImGui::GetFontSize();
        const float target = line.fontSize > 0.0f ? line.fontSize : wordSize(line.glyphSize, inkPerSize(), current);
        ImGui::PushFont(nullptr, ImGui::GetStyle().FontSizeBase * target / current);
        g_lastWordSize = ImGui::GetFontSize();
    }
    ~SourceSize()
    {
        ImGui::PopFont();
    }
    SourceSize(const SourceSize &) = delete;
    SourceSize &operator=(const SourceSize &) = delete;
};

/// The familiarity legend's handle: one swatch per state, before the
/// translation, at the translation's size. Pointing at it opens the
/// legend under the strip (FR-004).
constexpr int32_t kSwatches = 3;
constexpr float kSwatchGap = 3.0f;

float swatchSize()
{
    return ImGui::GetTextLineHeight() * kRubyScale;
}

float legendWidth()
{
    return swatchSize() * kSwatches + kSwatchGap * (kSwatches - 1) + kTokenGap;
}

float measureAt(const std::string &text, float scale)
{
    return ImGui::CalcTextSize(text.c_str()).x * scale;
}

/// The ruby run for one token: the form on screen, aligned against the
/// dictionary form so an inflected word's reading sits over the right
/// characters. Decided in core; this only asks.
std::vector<Nihongo::FuriganaSegment> segmentsFor(const Token &token)
{
    if (token.annotations)
    {
        return *token.annotations;
    }
    if (token.reading.empty())
    {
        // No reading: kana already, or the dictionary does not know it.
        // One segment, no ruby - never a blank line where a reading would be.
        return {Nihongo::FuriganaSegment{token.surface, ""}};
    }
    if (!token.dictionaryForm.empty() && token.dictionaryForm != token.surface)
    {
        return Nihongo::distributeFuriganaForDisplay(token.surface, token.dictionaryForm, token.reading);
    }
    return Nihongo::distributeFurigana(token.surface, token.reading);
}

/// Each token's ruby run, in the line's order.
using Ruby = std::vector<std::vector<Nihongo::FuriganaSegment>>;

Ruby rubyOf(const Line &line)
{
    Ruby out;
    out.reserve(line.tokens.size());
    for (const Token &token : line.tokens)
    {
        out.push_back(segmentsFor(token));
    }
    return out;
}

/// The strip's own line's runs, aligned once when the line is set: a frame
/// measures the line twice and draws it once, and aligned there each word's
/// reading was worked out three times a frame for a line that had not
/// changed.
Ruby g_ruby;

/// @p line's runs: the strip's, made when it was set, or - for a line that
/// is not the strip's, the tour's - made into @p scratch, once per call.
const Ruby &rubyFor(const Line &line, Ruby &scratch)
{
    if (&line == &g_line)
    {
        return g_ruby;
    }
    scratch = rubyOf(line);
    return scratch;
}

/// Which palette role paints this word. The only place familiarity becomes
/// a colour; the rule that produced the familiarity is elsewhere and has
/// its own tests.
ImVec4 colourOf(Familiarity f)
{
    const KaiwaPalette &p = kaiwaTheme();
    switch (f)
    {
    case Familiarity::New:
        return p.wordNew;
    case Familiarity::Learning:
        return p.wordLearning;
    case Familiarity::Known:
        return p.wordKnown;
    }
    return p.wordKnown;
}

/// The translation beneath the words, or the honest absence of one. Never
/// text without a named source - that invariant is translation_source.cc's
/// whole reason to exist, and this is the only place it is drawn.
std::string translationText(const Line &line)
{
    return translationRowText(line.translation);
}

struct Measured
{
    std::vector<RubyLayout> layouts;
    std::vector<Row> rows;
    float rowHeight = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
};

/// What a line without words shows beneath its text: that none of it is a
/// word - or, while its words are still being looked up, its translation
/// row, since "no words" is not known yet.
std::string beneathPlainText(const Line &line)
{
    return line.wordsPending ? translationText(line) : std::string(KaiwaUI::Text::tr("watch.no_words"));
}

Measured measureLine(const Line &line, const Ruby &ruby, float maxWidth, const std::string &note)
{
    Measured m;
    const float baseHeight = ImGui::GetTextLineHeight();
    const float inner = std::max(1.0f, maxWidth - 2.0f * kPadX);

    if (line.noWordsRecognised || line.tokens.empty())
    {
        // The menu, the logo, the line of Latin text. Show what was read.
        // As wide as the wider of the text and the notice under it: sized
        // by the text alone, a short text (a two-letter logo) left the
        // notice running out of the strip - and a translated notice is
        // longer still (spec 024).
        const float notice = ImGui::CalcTextSize(beneathPlainText(line).c_str()).x * kRubyScale;
        m.rowHeight = baseHeight;
        m.width = std::min(inner, std::max(ImGui::CalcTextSize(line.text.c_str()).x, notice)) + 2.0f * kPadX;
        m.height = baseHeight + kTranslationGap + baseHeight * kRubyScale + 2.0f * kPadY;
        return m;
    }

    m.layouts.reserve(line.tokens.size());
    std::vector<float> widths;
    widths.reserve(line.tokens.size());
    for (const std::vector<Nihongo::FuriganaSegment> &segments : ruby)
    {
        RubyLayout layout = layoutFurigana(segments, measureAt, kRubyScale, kLineGap, baseHeight);
        m.rowHeight = std::max(m.rowHeight, layout.height);
        widths.push_back(layout.width + kTokenGap);
        m.layouts.push_back(std::move(layout));
    }
    if (m.rowHeight <= 0.0f)
    {
        m.rowHeight = baseHeight;
    }

    m.rows = wrapTokens(widths, inner, std::max<int32_t>(1, line.maxRows));
    float widest = 0.0f;
    for (const Row &row : m.rows)
    {
        widest = std::max(widest, row.width);
    }
    // The trailing gap of the last token on a row is not ink.
    widest = std::max(0.0f, widest - kTokenGap);

    // The translation row: the legend's swatches, then the text. Counted
    // in the width, so a long line or a translated notice fits instead
    // of running out of the strip.
    if (!line.showTranslation)
    {
        m.width = std::min(inner, widest) + 2.0f * kPadX;
        m.height = m.rowHeight * static_cast<float>(std::max<std::size_t>(1, m.rows.size())) + 2.0f * kPadY;
        return m;
    }
    const float translationHeight = ImGui::CalcTextSize("A").y;
    const float translationWidth = legendWidth() + ImGui::CalcTextSize(translationText(line).c_str()).x * kRubyScale;
    m.width = std::min(inner, std::max(widest, translationWidth)) + 2.0f * kPadX;
    m.height = m.rowHeight * static_cast<float>(std::max<std::size_t>(1, m.rows.size())) + kTranslationGap +
               translationHeight + 2.0f * kPadY;
    if (!note.empty())
    {
        // Wrapped to the strip's width, at the translation's size.
        const float wrap = (m.width - 2.0f * kPadX) / kRubyScale;
        const ImVec2 noteSize = ImGui::CalcTextSize(note.c_str(), nullptr, false, wrap);
        m.height += kTranslationGap + noteSize.y * kRubyScale;
    }
    return m;
}

} // namespace

void setLine(Line line)
{
    g_line = std::move(line);
    g_ruby = rubyOf(g_line);
    g_hasLine = true;
}

void clearLine()
{
    g_line = Line{};
    g_ruby.clear();
    g_hasLine = false;
    g_note.clear();
}

void setTranslation(TranslationLine translation)
{
    g_line.translation = std::move(translation);
}

void setNote(std::string note)
{
    g_note = std::move(note);
}

bool hasLine()
{
    return g_hasLine;
}

const Line &currentLine()
{
    return g_line;
}

Rect desiredSize(float maxWidth)
{
    if (!g_hasLine)
    {
        return Rect{};
    }
    return desiredSize(g_line, maxWidth, g_note);
}

Metrics metrics(float fontSize)
{
    Line line;
    line.fontSize = fontSize;
    const SourceSize size(line);
    Metrics m;
    // As measureLine: every word's ruby layout keeps its reading's room.
    m.rowHeight = ImGui::GetTextLineHeight() * (1.0f + kRubyScale) + kLineGap;
    m.padX = kPadX;
    m.padY = kPadY;
    m.tokenGap = kTokenGap;
    m.rubyScale = kRubyScale;
    return m;
}

Rect desiredSize(const Line &line, float maxWidth, const std::string &note)
{
    const SourceSize size(line);
    Ruby scratch;
    const Measured m = measureLine(line, rubyFor(line, scratch), maxWidth, note);
    Rect out;
    out.w = m.width;
    out.h = m.height;
    return out;
}

Hover draw()
{
    if (!g_hasLine)
    {
        return Hover{};
    }
    return draw(g_line, g_note);
}

float lastWordSize()
{
    return g_lastWordSize;
}

Hover draw(const Line &line, const std::string &note)
{
    const SourceSize size(line);
    Hover hover;
    // Only this window's own pointer: the strip never takes focus, but it
    // does see the mouse (it is not click-through; research R1).
    const bool pointerHere = ImGui::IsWindowHovered();
    const auto pointingAt = [pointerHere](const ImVec2 &min, const ImVec2 &max)
    { return pointerHere && ImGui::IsMouseHoveringRect(min, max, false); };

    const KaiwaPalette &palette = kaiwaTheme();
    const float avail = ImGui::GetContentRegionAvail().x + 2.0f * kPadX;
    Ruby scratch;
    const Ruby &ruby = rubyFor(line, scratch);
    const Measured m = measureLine(line, ruby, avail, note);

    ImDrawList *drawList = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();
    const float fontSize = ImGui::GetFontSize();
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const ImU32 rubyColour = ImGui::GetColorU32(palette.inkSoft);

    float y = origin.y + kPadY;

    if (line.noWordsRecognised || line.tokens.empty())
    {
        // Say what was on screen, and say that none of it was a word. A
        // strip that renders blank here looks like a strip that is broken.
        drawList->AddText(font, fontSize, ImVec2(origin.x + kPadX, y), ImGui::GetColorU32(palette.ink),
                          line.text.c_str());
        y += ImGui::GetTextLineHeight() + kTranslationGap;
        drawList->AddText(font, fontSize * kRubyScale, ImVec2(origin.x + kPadX, y), rubyColour,
                          beneathPlainText(line).c_str());
        ImGui::Dummy(ImVec2(m.width, m.height));
        return hover;
    }

    // Each row through the one widget (spec 025 US1): the strip still
    // decides which words make a row (wrapTokens, its own tested rule);
    // the widget lays the row out, draws it and says which word the
    // pointer is on. Ruby aligned here, against the dictionary form.
    int32_t rowIndex = 0;
    for (const Row &row : m.rows)
    {
        JText::Request request;
        for (std::size_t i = row.firstToken; i < row.endToken && i < line.tokens.size() && i < ruby.size(); ++i)
        {
            const Token &token = line.tokens[i];
            JText::Token word;
            word.text = token.surface;
            word.rubySegments = ruby[i];
            word.actionable = true;
            word.dim = token.dim;
            word.role = token.familiarity == Familiarity::New        ? JText::ColourRole::WordNew
                        : token.familiarity == Familiarity::Learning ? JText::ColourRole::WordLearning
                                                                     : JText::ColourRole::WordKnown;
            request.tokens.push_back(std::move(word));
        }
        request.fontSize = fontSize;
        request.rubyScale = kRubyScale;
        request.lineGap = kLineGap;
        request.wordGap = kTokenGap;
        const JText::Layout layout = JText::layout(request, JText::measureWithCurrentFont());
        ImGui::PushID(rowIndex++);
        const JText::Interaction seen = JText::draw("row", layout, request.tokens, ImVec2(origin.x + kPadX, y));
        ImGui::PopID();
        if (seen.hovered >= 0)
        {
            hover.token = static_cast<int32_t>(row.firstToken) + seen.hovered;
        }
        y += m.rowHeight;
    }

    if (!line.showTranslation)
    {
        ImGui::Dummy(ImVec2(m.width, m.height));
        return hover;
    }
    y += kTranslationGap;
    // The legend's swatches, in the words' own colours, then the line.
    const float swatch = swatchSize();
    const float lineHeight = ImGui::GetTextLineHeight() * kRubyScale;
    float sx = origin.x + kPadX;
    const Familiarity states[kSwatches] = {Familiarity::New, Familiarity::Learning, Familiarity::Known};
    for (const Familiarity state : states)
    {
        drawList->AddRectFilled(ImVec2(sx, y + (lineHeight - swatch) * 0.5f),
                                ImVec2(sx + swatch, y + (lineHeight + swatch) * 0.5f),
                                ImGui::GetColorU32(colourOf(state)), swatch * 0.25f);
        sx += swatch + kSwatchGap;
    }
    hover.legend = pointingAt(ImVec2(origin.x + kPadX, y), ImVec2(sx, y + lineHeight));

    const float textX = origin.x + kPadX + legendWidth();
    const std::string translation = translationText(line);
    drawList->AddText(font, fontSize * kRubyScale, ImVec2(textX, y), rubyColour, translation.c_str());
    const float translationRight = textX + ImGui::CalcTextSize(translation.c_str()).x * kRubyScale;
    hover.translation = pointingAt(ImVec2(textX, y), ImVec2(translationRight, y + lineHeight));

    if (!note.empty())
    {
        y += lineHeight + kTranslationGap;
        const float wrap = (m.width - 2.0f * kPadX) / kRubyScale;
        drawList->AddText(font, fontSize * kRubyScale, ImVec2(origin.x + kPadX, y), ImGui::GetColorU32(palette.ink),
                          note.c_str(), nullptr, wrap * kRubyScale);
    }

    ImGui::Dummy(ImVec2(m.width, m.height));
    return hover;
}

} // namespace KaiwaUI::Strip
