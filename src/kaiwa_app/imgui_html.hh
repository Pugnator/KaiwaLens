#pragma once
// imgui_html.hh — Lightweight HTML-to-ImGui text renderer
//
// Parses a subset of HTML commonly found in Anki cards and renders
// styled text using ImGui primitives.  Because the app loads only a
// single font (NotoSans with Japanese glyphs), bold/italic are
// simulated with colour tints rather than separate font faces.
//
// Supported tags:
//   <b>, <strong>         — bold highlight (brighter colour)
//   <i>, <em>             — italic tint (slightly cyan)
//   <u>                   — underline (drawn manually)
//   <br>, <br/>           — line break
//   <div>, <p>            — block break (newline)
//   <ruby>...<rt>...</rt></ruby> — furigana (small text above)
//   <span style="color:…"> — coloured text
//   <style>…</style>      — stripped entirely
//   <script>…</script>    — stripped entirely
//
// HTML entities: &amp; &lt; &gt; &nbsp; &quot; &#NNN; &#xHHH;

#include "imgui.h"
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace ImHtml
{

// ── Style state ─────────────────────────────────────────────────
struct Style
{
    bool bold = false;
    bool italic = false;
    bool underline = false;
    ImVec4 color{1.0f, 1.0f, 1.0f, 1.0f}; // default white
    bool hasCustomColor = false;
};

// ── Text segment ────────────────────────────────────────────────
struct Segment
{
    enum Kind
    {
        Text,
        Newline,
        Furigana
    };
    Kind kind = Text;
    std::string text;
    std::string ruby; // only for Furigana kind
    Style style;
};

// ── Internal helpers ────────────────────────────────────────────
namespace detail
{

inline std::string decodeEntities(std::string_view sv)
{
    std::string out;
    out.reserve(sv.size());

    size_t i = 0;
    while (i < sv.size())
    {
        if (sv[i] == '&')
        {
            auto semi = sv.find(';', i);
            if (semi != std::string_view::npos && (semi - i) < 12)
            {
                auto ent = sv.substr(i + 1, semi - i - 1);
                if (ent == "amp")
                {
                    out += '&';
                    i = semi + 1;
                    continue;
                }
                if (ent == "lt")
                {
                    out += '<';
                    i = semi + 1;
                    continue;
                }
                if (ent == "gt")
                {
                    out += '>';
                    i = semi + 1;
                    continue;
                }
                if (ent == "nbsp")
                {
                    out += ' ';
                    i = semi + 1;
                    continue;
                }
                if (ent == "quot")
                {
                    out += '"';
                    i = semi + 1;
                    continue;
                }
                if (ent == "apos")
                {
                    out += '\'';
                    i = semi + 1;
                    continue;
                }
                // &#NNN; numeric
                if (ent.size() > 1 && ent[0] == '#')
                {
                    char32_t cp = 0;
                    if (ent[1] == 'x' || ent[1] == 'X')
                    {
                        cp = static_cast<char32_t>(std::strtoul(std::string(ent.substr(2)).c_str(), nullptr, 16));
                    }
                    else
                    {
                        cp = static_cast<char32_t>(std::strtoul(std::string(ent.substr(1)).c_str(), nullptr, 10));
                    }
                    // Simple UTF-8 encode
                    if (cp < 0x80)
                    {
                        out += static_cast<char>(cp);
                    }
                    else if (cp < 0x800)
                    {
                        out += static_cast<char>(0xC0 | (cp >> 6));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    else if (cp < 0x10000)
                    {
                        out += static_cast<char>(0xE0 | (cp >> 12));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    else
                    {
                        out += static_cast<char>(0xF0 | (cp >> 18));
                        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                        out += static_cast<char>(0x80 | (cp & 0x3F));
                    }
                    i = semi + 1;
                    continue;
                }
            }
        }
        out += sv[i];
        ++i;
    }
    return out;
}

// Case-insensitive prefix check
inline bool tagIs(std::string_view tag, const char *name)
{
    size_t len = std::strlen(name);
    if (tag.size() < len)
    {
        return false;
    }
    for (size_t j = 0; j < len; ++j)
    {
        char a = tag[j];
        if (a >= 'A' && a <= 'Z')
        {
            a += 32;
        }
        char b = name[j];
        if (b >= 'A' && b <= 'Z')
        {
            b += 32;
        }
        if (a != b)
        {
            return false;
        }
    }
    // tag must be exactly name, or followed by space/> (for attributes)
    return tag.size() == len || tag[len] == ' ' || tag[len] == '>' || tag[len] == '/' || tag[len] == '\t'; //-V557
}

// Extract color from style="color:…" or style="color: …"
inline ImVec4 parseColorAttr(std::string_view tag)
{
    // Look for color: in the tag
    auto pos = tag.find("color:");
    if (pos == std::string_view::npos)
    {
        pos = tag.find("color :");
    }
    if (pos == std::string_view::npos)
    {
        return {1, 1, 1, 1};
    }

    pos = tag.find_first_not_of(" \t", pos + 6);
    if (pos >= tag.size())
    {
        return {1, 1, 1, 1};
    }

    // skip past colon if found again
    if (tag[pos] == ':')
    {
        pos = tag.find_first_not_of(" \t", pos + 1);
    }
    if (pos >= tag.size())
    {
        return {1, 1, 1, 1};
    }

    // Extract the color value (up to ; or " or ')
    auto end = tag.find_first_of(";\"'>", pos);
    if (end == std::string_view::npos)
    {
        end = tag.size();
    }
    auto val = tag.substr(pos, end - pos);

    // Trim whitespace
    while (!val.empty() && (val.back() == ' ' || val.back() == '\t'))
    {
        val.remove_suffix(1);
    }

    // #RRGGBB or #RGB
    if (!val.empty() && val[0] == '#')
    {
        std::string hex(val.substr(1));
        uint32_t r = 0, g = 0, b = 0;
        if (hex.size() == 6)
        {
            r = static_cast<uint32_t>(std::strtoul(hex.substr(0, 2).c_str(), nullptr, 16));
            g = static_cast<uint32_t>(std::strtoul(hex.substr(2, 2).c_str(), nullptr, 16));
            b = static_cast<uint32_t>(std::strtoul(hex.substr(4, 2).c_str(), nullptr, 16));
        }
        else if (hex.size() == 3)
        {
            r = static_cast<uint32_t>(std::strtoul(hex.substr(0, 1).c_str(), nullptr, 16)) * 17;
            g = static_cast<uint32_t>(std::strtoul(hex.substr(1, 1).c_str(), nullptr, 16)) * 17;
            b = static_cast<uint32_t>(std::strtoul(hex.substr(2, 1).c_str(), nullptr, 16)) * 17;
        }
        return ImVec4(static_cast<float>(r) / 255.0f, static_cast<float>(g) / 255.0f, static_cast<float>(b) / 255.0f,
                      1.0f);
    }

    // Named colours (common subset)
    std::string lower;
    for (char c : val)
    {
        lower += (c >= 'A' && c <= 'Z') ? static_cast<char>(c + 32) : c;
    }

    if (lower == "red")
    {
        return {1.0f, 0.0f, 0.0f, 1.0f};
    }
    if (lower == "green")
    {
        return {0.0f, 0.5f, 0.0f, 1.0f};
    }
    if (lower == "blue")
    {
        return {0.0f, 0.0f, 1.0f, 1.0f};
    }
    if (lower == "yellow")
    {
        return {1.0f, 1.0f, 0.0f, 1.0f};
    }
    if (lower == "orange")
    {
        return {1.0f, 0.65f, 0.0f, 1.0f};
    }
    if (lower == "purple")
    {
        return {0.5f, 0.0f, 0.5f, 1.0f};
    }
    if (lower == "white")
    {
        return {1.0f, 1.0f, 1.0f, 1.0f};
    }
    if (lower == "black")
    {
        return {0.0f, 0.0f, 0.0f, 1.0f};
    }
    if (lower == "gray" || lower == "grey")
    {
        return {0.5f, 0.5f, 0.5f, 1.0f};
    }
    if (lower == "cyan")
    {
        return {0.0f, 1.0f, 1.0f, 1.0f};
    }
    if (lower == "magenta")
    {
        return {1.0f, 0.0f, 1.0f, 1.0f};
    }
    if (lower == "pink")
    {
        return {1.0f, 0.75f, 0.8f, 1.0f};
    }

    // rgb(R,G,B) format
    if (lower.size() > 4 && lower.substr(0, 4) == "rgb(")
    {
        auto inner = lower.substr(4, lower.size() - 5); // strip rgb( and )
        uint32_t rv = 0, gv = 0, bv = 0;
        if (std::sscanf(inner.c_str(), "%u,%u,%u", &rv, &gv, &bv) == 3 ||
            std::sscanf(inner.c_str(), "%u, %u, %u", &rv, &gv, &bv) == 3)
        {
            return ImVec4(static_cast<float>(rv) / 255.0f, static_cast<float>(gv) / 255.0f,
                          static_cast<float>(bv) / 255.0f, 1.0f);
        }
    }

    return {1, 1, 1, 1};
}

} // namespace detail

// ── Parser ──────────────────────────────────────────────────────
inline std::vector<Segment> parse(const char *html, const ImVec4 &baseColor = {1, 1, 1, 1})
{
    std::vector<Segment> segs;
    if (!html || !html[0])
    {
        return segs;
    }

    std::string_view sv(html);
    Style curStyle;
    curStyle.color = baseColor;

    // Style stack for nested tags
    struct StyleFrame
    {
        std::string tag;
        Style prevStyle;
    };
    std::vector<StyleFrame> stack;

    // State for <ruby> parsing
    bool inRuby = false;
    std::string rubyBase;
    std::string rubyText;
    bool inRt = false;

    // Skip <style>…</style> and <script>…</script> blocks
    // Also strip <!-- comments -->

    size_t i = 0;
    std::string accum; // accumulated text between tags

    auto flushText = [&]()
    {
        if (accum.empty())
        {
            return;
        }
        // HTML whitespace normalisation: collapse runs of \n, \r, \t, space
        // into a single space (per HTML spec, source newlines are whitespace).
        std::string norm;
        norm.reserve(accum.size());
        bool lastWasSpace = false;
        for (char ch : accum)
        {
            if (ch == '\n' || ch == '\r' || ch == '\t' || ch == ' ')
            {
                if (!lastWasSpace)
                {
                    norm += ' ';
                }
                lastWasSpace = true;
            }
            else
            {
                norm += ch;
                lastWasSpace = false;
            }
        }
        if (norm.empty())
        {
            return;
        }
        Segment seg;
        seg.kind = Segment::Text; //-V1048
        seg.text = detail::decodeEntities(norm);
        seg.style = curStyle;
        segs.push_back(std::move(seg));
        accum.clear();
    };

    while (i < sv.size())
    {
        if (sv[i] == '<')
        {
            // Find closing >
            auto close = sv.find('>', i);
            if (close == std::string_view::npos)
            {
                // Malformed — treat rest as text
                accum += sv.substr(i);
                break;
            }

            auto tagContent = sv.substr(i + 1, close - i - 1);
            // Trim leading whitespace in tag
            while (!tagContent.empty() && (tagContent[0] == ' ' || tagContent[0] == '\t'))
            {
                tagContent.remove_prefix(1);
            }

            bool isClose = (!tagContent.empty() && tagContent[0] == '/');
            if (isClose)
            {
                tagContent.remove_prefix(1);
            }
            while (!tagContent.empty() && (tagContent[0] == ' ' || tagContent[0] == '\t'))
            {
                tagContent.remove_prefix(1);
            }

            // Self-closing "<br/>": the slash is dropped and the tag is
            // handled as its opening form.
            if (!tagContent.empty() && tagContent.back() == '/')
            {
                tagContent.remove_suffix(1);
            }

            // ── Handle specific tags ──

            // <style>…</style> — skip entire block
            if (!isClose && detail::tagIs(tagContent, "style"))
            {
                auto endTag = sv.find("</style>", close);
                if (endTag == std::string_view::npos)
                {
                    endTag = sv.find("</STYLE>", close);
                }
                if (endTag != std::string_view::npos)
                {
                    i = endTag + 8;
                }
                else
                {
                    i = sv.size();
                }
                continue;
            }

            // <script>…</script> — skip entire block
            if (!isClose && detail::tagIs(tagContent, "script"))
            {
                auto endTag = sv.find("</script>", close);
                if (endTag == std::string_view::npos)
                {
                    endTag = sv.find("</SCRIPT>", close);
                }
                if (endTag != std::string_view::npos)
                {
                    i = endTag + 9;
                }
                else
                {
                    i = sv.size();
                }
                continue;
            }

            // <!-- comment --> — skip
            if (tagContent.size() > 2 && tagContent[0] == '!' && tagContent[1] == '-' && tagContent[2] == '-')
            {
                auto endComment = sv.find("-->", i);
                if (endComment != std::string_view::npos)
                {
                    i = endComment + 3;
                }
                else
                {
                    i = sv.size();
                }
                continue;
            }

            // <br> / <br/> — newline
            if (detail::tagIs(tagContent, "br"))
            {
                if (inRuby)
                {
                    if (inRt)
                    {
                        rubyText += '\n';
                    }
                    else
                    {
                        rubyBase += '\n';
                    }
                }
                else
                {
                    flushText();
                    segs.push_back({Segment::Newline, {}, {}, curStyle});
                }
                i = close + 1;
                continue;
            }

            // <div>, <p> — block-level (newline before content)
            if (detail::tagIs(tagContent, "div") || detail::tagIs(tagContent, "p"))
            {
                if (!isClose && !inRuby)
                {
                    flushText();
                    // Only add newline if there's preceding content
                    if (!segs.empty() && segs.back().kind != Segment::Newline)
                    {
                        segs.push_back({Segment::Newline, {}, {}, curStyle});
                    }
                }
                else if (isClose && !inRuby)
                {
                    flushText();
                    if (!segs.empty() && segs.back().kind != Segment::Newline)
                    {
                        segs.push_back({Segment::Newline, {}, {}, curStyle});
                    }
                }
                i = close + 1;
                continue;
            }

            // <ruby> — furigana container
            if (detail::tagIs(tagContent, "ruby"))
            {
                if (!isClose)
                {
                    flushText();
                    inRuby = true;
                    rubyBase.clear();
                    rubyText.clear();
                    inRt = false;
                }
                else
                {
                    // Closing </ruby> — emit furigana segment
                    Segment seg;
                    seg.kind = Segment::Furigana;
                    seg.text = detail::decodeEntities(rubyBase);
                    seg.ruby = detail::decodeEntities(rubyText);
                    seg.style = curStyle;
                    segs.push_back(std::move(seg));
                    inRuby = false;
                    inRt = false;
                    rubyBase.clear();
                    rubyText.clear();
                }
                i = close + 1;
                continue;
            }

            // <rt> — ruby text (furigana reading)
            if (detail::tagIs(tagContent, "rt"))
            {
                if (!isClose)
                {
                    inRt = true;
                }
                else
                {
                    inRt = false;
                }
                i = close + 1;
                continue;
            }

            // <rp> — ruby parenthesis (strip)
            if (detail::tagIs(tagContent, "rp"))
            {
                // Skip content until </rp>
                if (!isClose)
                {
                    auto endRp = sv.find("</rp>", close);
                    if (endRp == std::string_view::npos)
                    {
                        endRp = sv.find("</RP>", close);
                    }
                    if (endRp != std::string_view::npos)
                    {
                        i = endRp + 5;
                    }
                    else
                    {
                        i = close + 1;
                    }
                }
                else
                {
                    i = close + 1;
                }
                continue;
            }

            // <b>, <strong> — bold
            if (detail::tagIs(tagContent, "b") || detail::tagIs(tagContent, "strong"))
            {
                if (!isClose)
                {
                    flushText();
                    stack.push_back({"b", curStyle});
                    curStyle.bold = true;
                }
                else
                {
                    flushText();
                    // Pop style
                    for (auto it = stack.rbegin(); it != stack.rend(); ++it)
                    {
                        if (it->tag == "b")
                        {
                            curStyle = it->prevStyle;
                            stack.erase(std::next(it).base());
                            break;
                        }
                    }
                }
                i = close + 1;
                continue;
            }

            // <i>, <em> — italic
            if (detail::tagIs(tagContent, "i") || detail::tagIs(tagContent, "em"))
            {
                if (!isClose)
                {
                    flushText();
                    stack.push_back({"i", curStyle});
                    curStyle.italic = true;
                }
                else
                {
                    flushText();
                    for (auto it = stack.rbegin(); it != stack.rend(); ++it)
                    {
                        if (it->tag == "i")
                        {
                            curStyle = it->prevStyle;
                            stack.erase(std::next(it).base());
                            break;
                        }
                    }
                }
                i = close + 1;
                continue;
            }

            // <u> — underline
            if (detail::tagIs(tagContent, "u"))
            {
                if (!isClose)
                {
                    flushText();
                    stack.push_back({"u", curStyle});
                    curStyle.underline = true;
                }
                else
                {
                    flushText();
                    for (auto it = stack.rbegin(); it != stack.rend(); ++it)
                    {
                        if (it->tag == "u")
                        {
                            curStyle = it->prevStyle;
                            stack.erase(std::next(it).base());
                            break;
                        }
                    }
                }
                i = close + 1;
                continue;
            }

            // <span style="color:…"> — coloured text
            if (detail::tagIs(tagContent, "span"))
            {
                if (!isClose)
                {
                    flushText();
                    Style prev = curStyle;
                    ImVec4 col = detail::parseColorAttr(tagContent);
                    // Check if color was actually found in the tag
                    if (tagContent.find("color") != std::string_view::npos)
                    {
                        curStyle.color = col;
                        curStyle.hasCustomColor = true;
                    }
                    stack.push_back({"span", prev});
                }
                else
                {
                    flushText();
                    for (auto it = stack.rbegin(); it != stack.rend(); ++it)
                    {
                        if (it->tag == "span")
                        {
                            curStyle = it->prevStyle;
                            stack.erase(std::next(it).base());
                            break;
                        }
                    }
                }
                i = close + 1;
                continue;
            }

            // Unknown tag — skip it silently
            i = close + 1;
            continue;
        }

        // Regular text character
        if (inRuby)
        {
            if (inRt)
            {
                rubyText += sv[i];
            }
            else
            {
                rubyBase += sv[i];
            }
        }
        else
        {
            accum += sv[i];
        }
        ++i;
    }

    // Flush remaining
    if (inRuby)
    {
        // Unterminated ruby — just emit as regular text
        Segment seg;
        seg.kind = Segment::Furigana;
        seg.text = detail::decodeEntities(rubyBase);
        seg.ruby = detail::decodeEntities(rubyText);
        seg.style = curStyle;
        segs.push_back(std::move(seg));
    }
    else
    {
        flushText();
    }

    return segs;
}

// ── Renderer ────────────────────────────────────────────────────
// Renders parsed HTML segments using ImGui drawing primitives.
// Wraps text at the available content width.
//
// baseColor  — colour for unstyled text (pass the label colour)
// fontScale  — optional overall font scale multiplier (default 1.0)
inline void render(const std::vector<Segment> &segments, const ImVec4 &baseColor = {1, 1, 1, 1}, float fontScale = 1.0f)
{
    if (segments.empty())
    {
        return;
    }

    ImDrawList *drawList = ImGui::GetWindowDrawList();
    float wrapWidth = ImGui::GetContentRegionAvail().x;
    ImFont *font = ImGui::GetFont();
    float fontSize = ImGui::GetFontSize() * fontScale;
    float lineHeight = fontSize * 1.2f;
    float rubyFontSize = fontSize * 0.55f;
    float rubyLineExtra = rubyFontSize * 1.1f;

    ImVec2 startPos = ImGui::GetCursorScreenPos();
    float curX = startPos.x;
    float curY = startPos.y;
    float lineStartX = startPos.x;
    float maxX = startPos.x; // track for final cursor advance

    // Bold tint: slightly brighter
    auto applyStyle = [&](const Style &s) -> ImVec4
    {
        ImVec4 c = s.hasCustomColor ? s.color : baseColor;
        if (s.bold)
        {
            c.x = (std::min)(c.x * 1.3f, 1.0f);
            c.y = (std::min)(c.y * 1.3f, 1.0f);
            c.z = (std::min)(c.z * 1.3f, 1.0f);
        }
        if (s.italic)
        {
            // Cyan-ish tint for italic
            c.x *= 0.85f;
            c.z = (std::min)(c.z * 1.15f, 1.0f);
        }
        return c;
    };

    // Word-wrapping text renderer for a single segment
    auto drawTextWrap = [&](const char *text, const Style &style, float scale)
    {
        if (!text || !text[0])
        {
            return;
        }

        ImVec4 col = applyStyle(style);
        ImU32 colU32 = ImGui::ColorConvertFloat4ToU32(col);
        float baseFontSize = ImGui::GetFontSize();
        float sc = (scale != fontScale) ? baseFontSize * scale : fontSize; //-V550
        float lh = sc * 1.2f;

        const char *p = text;
        while (*p)
        {
            // Find next word boundary or force-break
            const char *wordEnd = p;
            while (*wordEnd && *wordEnd != ' ' && *wordEnd != '\n' && *wordEnd != '\t')
            {
                ++wordEnd;
            }

            // Measure this word
            ImVec2 wordSize = font->CalcTextSizeA(sc, FLT_MAX, 0.0f, p, wordEnd);

            // Wrap if needed
            if (curX > lineStartX && (curX - lineStartX + wordSize.x) > wrapWidth)
            {
                curX = lineStartX;
                curY += lh;
            }

            // Draw the word
            drawList->AddText(font, sc, ImVec2(curX, curY), colU32, p, wordEnd);

            // Underline
            if (style.underline)
            {
                float uy = curY + sc + 1.0f;
                drawList->AddLine(ImVec2(curX, uy), ImVec2(curX + wordSize.x, uy), colU32, 1.0f);
            }

            curX += wordSize.x;
            if (curX > maxX)
            {
                maxX = curX;
            }
            p = wordEnd;

            // Consume whitespace / newline
            if (*p == '\n')
            {
                curX = lineStartX;
                curY += lh;
                ++p;
            }
            else if (*p == ' ' || *p == '\t')
            {
                ImVec2 spSize = font->CalcTextSizeA(sc, FLT_MAX, 0.0f, " ");
                curX += spSize.x;
                ++p;
            }
        }
    };

    for (const auto &seg : segments)
    {
        switch (seg.kind)
        {
        case Segment::Newline:
            curX = lineStartX;
            curY += lineHeight;
            break;

        case Segment::Furigana:
        {
            // Draw furigana (small) above the base text
            ImVec2 baseSize = font->CalcTextSizeA(fontSize, FLT_MAX, 0.0f, seg.text.c_str());

            // Wrap if needed
            if (curX > lineStartX && (curX - lineStartX + baseSize.x) > wrapWidth)
            {
                curX = lineStartX;
                curY += lineHeight + rubyLineExtra;
            }

            ImVec4 col = applyStyle(seg.style);
            ImU32 colU32 = ImGui::ColorConvertFloat4ToU32(col);
            ImU32 rubyCol = ImGui::ColorConvertFloat4ToU32(ImVec4(0.7f, 0.7f, 0.9f, 0.9f));

            // Ruby text centred above
            if (!seg.ruby.empty())
            {
                ImVec2 rubySize = font->CalcTextSizeA(rubyFontSize, FLT_MAX, 0.0f, seg.ruby.c_str());
                float rubyX = curX + (baseSize.x - rubySize.x) * 0.5f;
                float rubyY = curY - rubyFontSize - 2.0f;
                // Ensure we have space; shift down if at top
                if (rubyY < startPos.y)
                {
                    float shift = startPos.y - rubyY + 2.0f;
                    curY += shift;
                    rubyY += shift;
                }
                drawList->AddText(font, rubyFontSize, ImVec2(rubyX, rubyY), rubyCol, seg.ruby.c_str());
            }

            // Base text
            drawList->AddText(font, fontSize, ImVec2(curX, curY), colU32, seg.text.c_str());

            if (seg.style.underline)
            {
                float uy = curY + fontSize + 1.0f;
                drawList->AddLine(ImVec2(curX, uy), ImVec2(curX + baseSize.x, uy), colU32, 1.0f);
            }

            curX += baseSize.x;
            if (curX > maxX)
            {
                maxX = curX;
            }
            break;
        }

        case Segment::Text:
            drawTextWrap(seg.text.c_str(), seg.style, fontScale);
            break;
        }
    }

    // Advance ImGui cursor past the rendered area
    float totalHeight = (curY - startPos.y) + lineHeight;
    ImGui::Dummy(ImVec2(wrapWidth, totalHeight));
}

// ── Convenience: parse + render in one call ─────────────────────
inline void renderHtml(const char *html, const ImVec4 &baseColor = {1, 1, 1, 1}, float fontScale = 1.0f)
{
    auto segs = parse(html, baseColor);
    render(segs, baseColor, fontScale);
}

} // namespace ImHtml
