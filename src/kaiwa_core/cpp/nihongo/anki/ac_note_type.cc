/**
 * @file ac_note_type.cc
 * @brief KaiwaLens's Anki note type ("Paper") and its field text.
 */

#include "nihongo/anki/ac_note_type.hh"

#include "nihongo/furigana.hh"

#include <cstdint>

namespace Anki
{

namespace
{
// Fonts are the ones each system already has: a card is read on the phone
// as often as on the desktop, and a web font would need the network or a
// file in every collection's media. Mincho for the word, Gothic for the
// rest; Noto last, for Android and Linux.
constexpr const char *kCss = R"css(.card {
  font-family: "Hiragino Sans", "Hiragino Kaku Gothic ProN", "Yu Gothic UI", "Yu Gothic", "Noto Sans CJK JP", "Noto Sans JP", sans-serif;
  font-size: 18px;
  line-height: 1.55;
  text-align: left;
  color: #1F1B16;
  background: #F7F3EA;
}
.kl { max-width: 34em; margin: 0 auto; padding: 1.5em 1em; }
.kl-word {
  font-family: "Hiragino Mincho ProN", "Yu Mincho", "YuMincho", "Noto Serif CJK JP", "Noto Serif JP", serif;
  font-weight: 700;
  text-align: center;
}
.kl-front { min-height: 70vh; display: flex; align-items: center; justify-content: center; }
.kl-front .kl-word { font-size: 72px; letter-spacing: 0.04em; }
.kl-back .kl-word { font-size: 50px; line-height: 1.5; }
.kl-word rt { font-size: 0.36em; letter-spacing: 0.06em; }
.kl-rule { border: 0; height: 1px; background: #D9D0BF; margin: 1em 0; }
.kl-meaning ol { margin: 0; padding-left: 1.4em; }
.kl-example { background: #EEE6D6; border-radius: 10px; padding: 0.8em 1em; margin-top: 1em; }
.kl-ja { font-size: 17px; line-height: 1.6; }
.kl-en { font-size: 14px; line-height: 1.45; color: #5B5348; margin-top: 0.3em; }
.kl-mark { color: #B23A22; font-weight: 700; }
.kl-tags { margin-top: 1.2em; display: flex; flex-wrap: wrap; gap: 8px; }
.kl-tags span { font-size: 12px; color: #5B5348; border: 1px solid #CFC5B2; border-radius: 999px; padding: 2px 10px; }
.nightMode.card, .nightMode .card { color: #EEE7D9; background: #1E1B17; }
.nightMode .kl-rule { background: #3A352E; }
.nightMode .kl-example { background: #2A2621; }
.nightMode .kl-en { color: #B8AE9D; }
.nightMode .kl-mark { color: #EE8A6F; }
.nightMode .kl-tags span { color: #B8AE9D; border-color: #4A443B; }
@media (max-width: 480px) {
  .kl-front .kl-word { font-size: 56px; }
  .kl-back .kl-word { font-size: 40px; }
}
)css";

constexpr const char *kFront =
    R"html(<div class="kl kl-front"><div class="kl-word" lang="ja">{{Expression}}</div></div>)html";

constexpr const char *kBack = R"html(<div class="kl kl-back">
<div class="kl-word" lang="ja">{{#Furigana}}{{furigana:Furigana}}{{/Furigana}}{{^Furigana}}{{Expression}}{{/Furigana}}</div>
<hr class="kl-rule" id="answer">
<div class="kl-meaning">{{Meaning}}</div>
{{#SentenceJa}}<div class="kl-example"><div class="kl-ja" lang="ja">{{SentenceJa}}</div>{{#SentenceEn}}<div class="kl-en">{{SentenceEn}}</div>{{/SentenceEn}}</div>{{/SentenceJa}}
<div class="kl-tags">{{#Level}}<span>{{Level}}</span>{{/Level}}{{#PartOfSpeech}}<span>{{PartOfSpeech}}</span>{{/PartOfSpeech}}</div>
</div>)html";
} // namespace

NoteTypeSpec kaiwaNoteType()
{
    return {kNoteTypeName,
            {"Expression", "Reading", "Furigana", "Meaning", "SentenceJa", "SentenceEn", "Level", "PartOfSpeech"},
            kCss,
            {{"Recognition", kFront, kBack}}};
}

std::string escapeHtml(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
    {
        switch (c)
        {
        case '&':
            out += "&amp;";
            break;
        case '<':
            out += "&lt;";
            break;
        case '>':
            out += "&gt;";
            break;
        case '"':
            out += "&quot;";
            break;
        case '\'':
            out += "&#39;";
            break;
        default:
            out += c;
        }
    }
    return out;
}

std::string bracketFurigana(std::string_view surface, std::string_view reading)
{
    if (reading.empty())
    {
        return {};
    }
    std::string out;
    bool anyReading = false;
    for (const auto &segment : Nihongo::distributeFurigana(surface, reading))
    {
        if (segment.furigana.empty())
        {
            out += segment.text;
            continue;
        }
        if (!out.empty())
        {
            out += ' ';
        }
        out += segment.text + "[" + segment.furigana + "]";
        anyReading = true;
    }
    return anyReading ? out : std::string();
}

std::string meaningsHtml(const std::vector<std::vector<std::string>> &senses)
{
    std::vector<std::string> lines;
    for (const auto &glosses : senses)
    {
        std::string line;
        for (const auto &gloss : glosses)
        {
            if (gloss.empty())
            {
                continue;
            }
            if (!line.empty())
            {
                line += "; ";
            }
            line += escapeHtml(gloss);
        }
        if (!line.empty())
        {
            lines.push_back(std::move(line));
        }
    }
    if (lines.size() == 1)
    {
        return lines.front();
    }
    std::string out;
    if (!lines.empty())
    {
        out = "<ol>";
        for (const auto &line : lines)
        {
            out += "<li>" + line + "</li>";
        }
        out += "</ol>";
    }
    return out;
}

std::string markedSentence(std::string_view sentence, const std::vector<std::string> &forms)
{
    for (const auto &form : forms)
    {
        if (form.empty())
        {
            continue;
        }
        if (const auto at = sentence.find(form); at != std::string_view::npos)
        {
            return escapeHtml(sentence.substr(0, at)) + "<span class=\"kl-mark\">" + escapeHtml(form) + "</span>" +
                   escapeHtml(sentence.substr(at + form.size()));
        }
    }
    return escapeHtml(sentence);
}

std::string escapeSearch(std::string_view text)
{
    std::string out;
    out.reserve(text.size());
    for (const char c : text)
    {
        if (c == '\\' || c == '"' || c == '*' || c == '_')
        {
            out += '\\';
        }
        out += c;
    }
    return out;
}

std::string jlptLabel(uint32_t level)
{
    if (level < 1 || level > 5)
    {
        return {};
    }
    return "N" + std::to_string(level);
}

} // namespace Anki
