/// @file lang_table.cc
/// @brief Interface languages as data (spec 024). See lang_table.hpp.

#include "lang_table.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>

namespace KaiwaUI::Lang
{

namespace
{

constexpr std::string_view kSourcePrefix = "# en:";
constexpr std::string_view kTermsBegin = "# == Terms ==";
constexpr std::string_view kTermsEnd = "# == End terms ==";

std::string_view trim(std::string_view s)
{
    const auto space = [](char c) { return c == ' ' || c == '\t'; };
    while (!s.empty() && space(s.front()))
    {
        s.remove_prefix(1);
    }
    while (!s.empty() && space(s.back()))
    {
        s.remove_suffix(1);
    }
    return s;
}

std::string lowerAscii(std::string_view s)
{
    std::string out(s);
    for (char &c : out)
    {
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return out;
}

/// The three escapes of contracts/lang-file.md; any other backslash stays.
std::string unescape(std::string_view s)
{
    std::string out;
    out.reserve(s.size());
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        if (s[i] == '\\' && i + 1 < s.size())
        {
            const char next = s[i + 1];
            if (next == 'n' || next == '\\' || next == 's')
            {
                out += next == 'n' ? '\n' : next == 's' ? ' ' : '\\';
                ++i;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

/// The inverse, as a file would carry the text: what "# en:" lines hold.
std::string escape(std::string_view s)
{
    std::string out;
    for (std::size_t i = 0; i < s.size(); ++i)
    {
        const char c = s[i];
        if (c == '\\')
        {
            out += "\\\\";
        }
        else if (c == '\n')
        {
            out += "\\n";
        }
        else if (c == ' ' && (i == 0 || i + 1 == s.size()))
        {
            out += "\\s";
        }
        else
        {
            out += c;
        }
    }
    return out;
}

bool validUtf8(std::string_view s, std::size_t &badAt)
{
    std::size_t i = 0;
    while (i < s.size())
    {
        const auto c = static_cast<unsigned char>(s[i]);
        std::size_t len = c < 0x80 ? 1 : (c >> 5) == 0x6 ? 2 : (c >> 4) == 0xE ? 3 : (c >> 3) == 0x1E ? 4 : 0;
        if (len == 0 || i + len > s.size())
        {
            badAt = i;
            return false;
        }
        for (std::size_t k = 1; k < len; ++k)
        {
            if ((static_cast<unsigned char>(s[i + k]) & 0xC0) != 0x80)
            {
                badAt = i;
                return false;
            }
        }
        i += len;
    }
    return true;
}

bool validSegmentChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_';
}

/// segment ('.' segment)+ with segment := [a-z0-9_]+
bool validKey(std::string_view key)
{
    if (key.empty() || key.front() == '.' || key.back() == '.')
    {
        return false;
    }
    bool dot = false;
    char prev = 0;
    for (char c : key)
    {
        if (c == '.')
        {
            if (prev == '.')
            {
                return false;
            }
            dot = true;
        }
        else if (!validSegmentChar(c))
        {
            return false;
        }
        prev = c;
    }
    return dot;
}

bool validPlaceholderName(std::string_view name)
{
    if (name.empty())
    {
        return false;
    }
    if (name.substr(0, 4) == "key:")
    {
        const std::string_view rest = name.substr(4);
        return !rest.empty() &&
               std::all_of(rest.begin(), rest.end(), [](char c) { return validSegmentChar(c) || c == '.'; });
    }
    return std::all_of(name.begin(), name.end(), [](char c) { return (c >= 'a' && c <= 'z') || c == '_'; });
}

bool parseCategory(std::string_view name, PluralCategory &out)
{
    static constexpr std::array<std::pair<std::string_view, PluralCategory>, 4> kNames = {{
        {"one", PluralCategory::One},
        {"few", PluralCategory::Few},
        {"many", PluralCategory::Many},
        {"other", PluralCategory::Other},
    }};
    for (const auto &[text, category] : kNames)
    {
        if (name == text)
        {
            out = category;
            return true;
        }
    }
    return false;
}

void diagnose(Language &lang, std::string_view area, int line, std::string message)
{
    lang.diagnostics.push_back({lang.code + "/" + std::string(area), line, std::move(message)});
}

/// Reads "# concept | use | never" rows between the terms markers.
void readTermsRow(Language &lang, std::string_view row)
{
    row = trim(row.substr(1)); // past '#'
    const std::size_t first = row.find('|');
    const std::size_t second = first == std::string_view::npos ? first : row.find('|', first + 1);
    if (second == std::string_view::npos)
    {
        return;
    }
    const std::string_view never = trim(row.substr(second + 1));
    if (lowerAscii(never) == "never")
    {
        return; // the header row
    }
    std::size_t start = 0;
    while (start <= never.size())
    {
        std::size_t comma = never.find(',', start);
        if (comma == std::string_view::npos)
        {
            comma = never.size();
        }
        const std::string_view term = trim(never.substr(start, comma - start));
        if (!term.empty())
        {
            lang.neverTerms.push_back(lowerAscii(term));
        }
        start = comma + 1;
    }
}

std::string joinForms(const Phrase &phrase)
{
    std::string out;
    for (const auto &[category, text] : phrase.forms)
    {
        if (!out.empty())
        {
            out += " | ";
        }
        out += escape(text);
    }
    return out;
}

} // namespace

const char *categoryName(PluralCategory category)
{
    switch (category)
    {
    case PluralCategory::One:
        return "one";
    case PluralCategory::Few:
        return "few";
    case PluralCategory::Many:
        return "many";
    case PluralCategory::Other:
        return "other";
    }
    return "other";
}

std::vector<PluralCategory> categoriesOf(PluralRule rule)
{
    switch (rule)
    {
    case PluralRule::Ru:
        return {PluralCategory::One, PluralCategory::Few, PluralCategory::Many};
    case PluralRule::En:
        break;
    }
    return {PluralCategory::One, PluralCategory::Other};
}

PluralCategory category(PluralRule rule, long long n)
{
    const unsigned long long v = n < 0 ? 0ULL - static_cast<unsigned long long>(n) : static_cast<unsigned long long>(n);
    switch (rule)
    {
    case PluralRule::Ru:
    {
        const auto mod10 = v % 10;
        const auto mod100 = v % 100;
        if (mod10 == 1 && mod100 != 11)
        {
            return PluralCategory::One;
        }
        if (mod10 >= 2 && mod10 <= 4 && (mod100 < 12 || mod100 > 14))
        {
            return PluralCategory::Few;
        }
        return PluralCategory::Many;
    }
    case PluralRule::En:
        break;
    }
    return v == 1 ? PluralCategory::One : PluralCategory::Other;
}

void parseInto(Language &lang, std::string_view area, std::string_view text)
{
    // INCTXT's trailing NUL, and a BOM an editor may have added.
    while (!text.empty() && text.back() == '\0')
    {
        text.remove_suffix(1);
    }
    if (text.substr(0, 3) == "\xEF\xBB\xBF")
    {
        text.remove_prefix(3);
    }
    std::size_t badAt = 0;
    if (!validUtf8(text, badAt))
    {
        diagnose(lang, area, 0, "not valid UTF-8 at byte " + std::to_string(badAt) + "; the file was not loaded");
        return;
    }

    const bool headersFile = area == "_language";
    if (!headersFile)
    {
        lang.areas.insert(std::string(area));
    }
    const std::string areaPrefix = std::string(area) + ".";

    bool inTerms = false;
    bool pendingSource = false;
    std::string source;
    std::string lastPluralKey; // the plural key whose forms are being read

    int lineNo = 0;
    std::size_t pos = 0;
    while (pos <= text.size())
    {
        std::size_t end = text.find('\n', pos);
        if (end == std::string_view::npos)
        {
            end = text.size();
        }
        std::string_view line = text.substr(pos, end - pos);
        pos = end + 1;
        ++lineNo;
        if (!line.empty() && line.back() == '\r')
        {
            line.remove_suffix(1);
        }
        const std::string_view trimmed = trim(line);

        if (trimmed.empty())
        {
            if (end == text.size())
            {
                break;
            }
            continue;
        }
        if (trimmed.front() == '#')
        {
            if (trimmed.substr(0, kSourcePrefix.size()) == kSourcePrefix)
            {
                pendingSource = true;
                source = std::string(trim(trimmed.substr(kSourcePrefix.size())));
            }
            else if (trimmed == kTermsBegin)
            {
                inTerms = true;
            }
            else if (trimmed == kTermsEnd)
            {
                inTerms = false;
            }
            else if (inTerms && headersFile)
            {
                readTermsRow(lang, trimmed);
            }
            continue;
        }

        const std::size_t eq = trimmed.find('=');
        if (eq == std::string_view::npos)
        {
            diagnose(lang, area, lineNo, "not a comment, a header or an entry (no '=')");
            continue;
        }
        const std::string_view name = trim(trimmed.substr(0, eq));
        const std::string value = unescape(trim(trimmed.substr(eq + 1)));

        if (name == "language" || name == "plural")
        {
            if (!headersFile)
            {
                diagnose(lang, area, lineNo, "'" + std::string(name) + "' belongs in _language.lang");
            }
            else if (name == "language")
            {
                lang.name = value;
            }
            else if (value == "en" || value == "ru")
            {
                lang.rule = value == "ru" ? PluralRule::Ru : PluralRule::En;
                lang.hasRule = true;
            }
            else
            {
                lang.rule = PluralRule::En;
                diagnose(lang, area, lineNo, "unknown plural rule '" + value + "'; English's is used");
            }
            continue;
        }
        if (name == "reviewed")
        {
            if (headersFile)
            {
                diagnose(lang, area, lineNo, "'reviewed' belongs in an area file");
            }
            else if (value.empty())
            {
                diagnose(lang, area, lineNo, "'reviewed =' needs who and when");
            }
            else
            {
                lang.reviewed[std::string(area)] = value;
            }
            continue;
        }
        if (headersFile)
        {
            diagnose(lang, area, lineNo, "phrases belong in an area file, not _language.lang");
            continue;
        }

        // key or key[form]
        std::string_view key = name;
        bool plural = false;
        PluralCategory form = PluralCategory::Other;
        if (const std::size_t open = name.find('['); open != std::string_view::npos)
        {
            if (name.back() != ']' || !parseCategory(name.substr(open + 1, name.size() - open - 2), form))
            {
                diagnose(lang, area, lineNo,
                         "'" + std::string(name) + "': the form must be [one], [few], [many] or [other]");
                continue;
            }
            key = name.substr(0, open);
            plural = true;
        }
        if (!validKey(key))
        {
            diagnose(lang, area, lineNo, "'" + std::string(key) + "' is not a key (lowercase segments joined by dots)");
            continue;
        }
        if (key.substr(0, areaPrefix.size()) != areaPrefix)
        {
            diagnose(lang, area, lineNo,
                     "'" + std::string(key) + "' is outside its area: keys here begin with '" + areaPrefix + "'");
            continue;
        }
        if (plural)
        {
            const auto used = categoriesOf(lang.rule);
            if (std::find(used.begin(), used.end(), form) == used.end())
            {
                diagnose(lang, area, lineNo,
                         "'" + std::string(name) + "': this language's plural rule has no '" + categoryName(form) +
                             "'");
                continue;
            }
        }

        const std::string keyText(key);
        auto found = lang.phrases.find(keyText);
        const bool continuesPlural = plural && found != lang.phrases.end() && found->second.isPlural() &&
                                     lastPluralKey == keyText && !found->second.forms.count(form);
        if (found != lang.phrases.end() && !continuesPlural)
        {
            if (plural != found->second.isPlural())
            {
                diagnose(lang, area, lineNo, "'" + keyText + "' is both a plain and a plural phrase");
            }
            else
            {
                diagnose(lang, area, lineNo, "'" + keyText + "' is defined twice; this line wins");
            }
            lang.phrases.erase(found);
            found = lang.phrases.end();
        }

        if (found == lang.phrases.end())
        {
            Phrase phrase;
            phrase.area = std::string(area);
            phrase.line = lineNo;
            phrase.hasSource = pendingSource;
            phrase.source = pendingSource ? source : std::string();
            found = lang.phrases.emplace(keyText, std::move(phrase)).first;
        }
        pendingSource = false;
        source.clear();

        if (plural)
        {
            found->second.forms[form] = value;
            lastPluralKey = keyText;
        }
        else
        {
            found->second.text = value;
            lastPluralKey.clear();
        }
    }
}

std::vector<std::string> placeholdersOf(std::string_view text)
{
    std::vector<std::string> names;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] != '{')
        {
            continue;
        }
        const std::size_t close = text.find('}', i + 1);
        if (close == std::string_view::npos)
        {
            break;
        }
        const std::string_view name = text.substr(i + 1, close - i - 1);
        if (validPlaceholderName(name))
        {
            if (std::find(names.begin(), names.end(), name) == names.end())
            {
                names.emplace_back(name);
            }
            i = close;
        }
    }
    return names;
}

namespace
{
template <typename Lookup> std::string fillWith(std::string_view text, Lookup &&lookup)
{
    std::string out;
    out.reserve(text.size() + 16);
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        if (text[i] == '{')
        {
            const std::size_t close = text.find('}', i + 1);
            if (close != std::string_view::npos)
            {
                const std::string_view name = text.substr(i + 1, close - i - 1);
                if (validPlaceholderName(name) && name.substr(0, 4) != "key:")
                {
                    if (const std::string_view *value = lookup(name))
                    {
                        out += *value;
                        i = close;
                        continue;
                    }
                }
            }
        }
        out += text[i];
    }
    return out;
}
} // namespace

std::string fill(std::string_view text, Args args)
{
    std::string_view hit;
    return fillWith(text,
                    [&](std::string_view name) -> const std::string_view *
                    {
                        for (const auto &[key, value] : args)
                        {
                            if (key == name)
                            {
                                hit = value;
                                return &hit;
                            }
                        }
                        return nullptr;
                    });
}

std::string fill(std::string_view text, const std::vector<std::pair<std::string, std::string>> &args)
{
    std::string_view hit;
    return fillWith(text,
                    [&](std::string_view name) -> const std::string_view *
                    {
                        for (const auto &[key, value] : args)
                        {
                            if (key == name)
                            {
                                hit = value;
                                return &hit;
                            }
                        }
                        return nullptr;
                    });
}

std::string pseudo(std::string_view english)
{
    // Every ASCII letter has a stand-in the bundled font can draw (Latin-1,
    // Greek, basic Cyrillic - checked against fonts/NotoSansJP-Regular.ttf
    // with fontTools on 2026-09-23). Accented where the font has the accent,
    // a look-alike from another script where it does not; the Cyrillic ones
    // exercise the same glyphs Russian will.
    static constexpr std::array<const char *, 26> kLower = {
        // aá bβ cç dð eé fƒ gɡ hη ií jĩ kκ lℓ mм nñ oö pр qφ rг s§ tт uü vν wω xх yý zζ
        "\xC3\xA1", "\xCE\xB2", "\xC3\xA7",     "\xC3\xB0", "\xC3\xA9", "\xC6\x92", "\xC9\xA1", "\xCE\xB7", "\xC3\xAD",
        "\xC4\xA9", "\xCE\xBA", "\xE2\x84\x93", "\xD0\xBC", "\xC3\xB1", "\xC3\xB6", "\xD1\x80", "\xCF\x86", "\xD0\xB3",
        "\xC2\xA7", "\xD1\x82", "\xC3\xBC",     "\xCE\xBD", "\xCF\x89", "\xD1\x85", "\xC3\xBD", "\xCE\xB6",
    };
    static constexpr std::array<const char *, 26> kUpper = {
        // AÁ BΒ CÇ DÐ EÉ F£ GБ HΗ IÍ JĨ KΚ LΛ MΜ NÑ OÖ PΡ QỌ RЯ S§ TΤ UÜ VŨ WШ XΧ YÝ ZΖ
        "\xC3\x81", "\xCE\x92", "\xC3\x87", "\xC3\x90", "\xC3\x89", "\xC2\xA3", "\xD0\x91", "\xCE\x97",     "\xC3\x8D",
        "\xC4\xA8", "\xCE\x9A", "\xCE\x9B", "\xCE\x9C", "\xC3\x91", "\xC3\x96", "\xCE\xA1", "\xE1\xBB\x8C", "\xD0\xAF",
        "\xC2\xA7", "\xCE\xA4", "\xC3\x9C", "\xC5\xA8", "\xD0\xA8", "\xCE\xA7", "\xC3\x9D", "\xCE\x96",
    };

    std::string out = "[";
    std::size_t chars = 0;
    for (std::size_t i = 0; i < english.size(); ++i)
    {
        const char c = english[i];
        if (c == '{')
        {
            const std::size_t close = english.find('}', i + 1);
            if (close != std::string_view::npos && validPlaceholderName(english.substr(i + 1, close - i - 1)))
            {
                out.append(english.substr(i, close - i + 1));
                chars += close - i + 1;
                i = close;
                continue;
            }
        }
        if (c >= 'a' && c <= 'z')
        {
            out += kLower[static_cast<std::size_t>(c - 'a')];
        }
        else if (c >= 'A' && c <= 'Z')
        {
            out += kUpper[static_cast<std::size_t>(c - 'A')];
        }
        else
        {
            out += c;
        }
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80)
        {
            ++chars;
        }
    }
    // Lengthen to 140% [H]: the common allowance for European languages.
    // Russian, the first real one, is the measurement (research R7).
    const std::size_t target = (chars * 14 + 9) / 10;
    out += ' ';
    for (std::size_t n = chars + 1; n < target; ++n)
    {
        out += '~';
    }
    out += ']';
    return out;
}

std::string sourceOf(const Phrase &english)
{
    return english.isPlural() ? joinForms(english) : escape(english.text);
}

const Phrase *resolve(const Language *chosen, const Language &english, std::string_view key)
{
    const std::string k(key);
    if (chosen != nullptr)
    {
        const auto found = chosen->phrases.find(k);
        if (found != chosen->phrases.end())
        {
            return &found->second;
        }
    }
    const auto found = english.phrases.find(k);
    return found != english.phrases.end() ? &found->second : nullptr;
}

std::string Status::summary() const
{
    if (released)
    {
        return "released";
    }
    std::string out = "draft:";
    const auto add = [&out](std::size_t n, const char *what)
    {
        if (n > 0)
        {
            out += (out.back() == ':' ? " " : ", ") + std::to_string(n) + " " + what;
        }
    };
    add(missing.size(), "missing");
    add(stale.size(), "stale");
    add(unreviewedAreas.size(), unreviewedAreas.size() == 1 ? "area unreviewed" : "areas unreviewed");
    add(missingAreas.size(), missingAreas.size() == 1 ? "area without a file" : "areas without a file");
    add(diagnostics, diagnostics == 1 ? "file problem" : "file problems");
    return out;
}

Status status(const Language &lang, const Language &english)
{
    Status s;
    if (&lang == &english || lang.code == english.code)
    {
        s.released = true;
        return s;
    }
    s.diagnostics = lang.diagnostics.size();

    for (const std::string &area : english.areas)
    {
        if (!lang.areas.count(area))
        {
            s.missingAreas.push_back(area);
        }
        else if (!lang.reviewed.count(area))
        {
            s.unreviewedAreas.push_back(area);
        }
    }

    const auto needed = categoriesOf(lang.rule);
    for (const auto &[key, en] : english.phrases)
    {
        const auto found = lang.phrases.find(key);
        if (found == lang.phrases.end())
        {
            s.missing.push_back(key);
            continue;
        }
        const Phrase &tr = found->second;
        bool complete = tr.isPlural() == en.isPlural();
        if (complete && tr.isPlural())
        {
            for (PluralCategory c : needed)
            {
                complete = complete && tr.forms.count(c) > 0;
            }
        }
        if (!complete)
        {
            s.missing.push_back(key);
        }
        else if (!tr.hasSource || tr.source != sourceOf(en))
        {
            s.stale.push_back(key);
        }
    }
    std::sort(s.missing.begin(), s.missing.end());
    std::sort(s.stale.begin(), s.stale.end());

    s.released = s.missing.empty() && s.stale.empty() && s.unreviewedAreas.empty() && s.missingAreas.empty() &&
                 s.diagnostics == 0;
    return s;
}

Choice choose(std::string_view setting, const std::vector<std::string> &windowsDisplay,
              const std::vector<std::string> &offered, const std::vector<std::string> &released)
{
    const auto contains = [](const std::vector<std::string> &v, std::string_view code)
    { return std::find(v.begin(), v.end(), code) != v.end(); };

    Choice choice;
    if (!setting.empty())
    {
        if (contains(offered, setting))
        {
            choice.code = std::string(setting);
            choice.reason = ChoiceReason::Chosen;
            return choice;
        }
        choice.note = "the setting names '" + std::string(setting) + "', which is " +
                      (contains(released, setting) ? "not offered" : "not a released language") + " in this build";
    }
    for (const std::string &tag : windowsDisplay)
    {
        const std::string primary = lowerAscii(tag.substr(0, tag.find('-')));
        if (contains(released, primary) && contains(offered, primary))
        {
            choice.code = primary;
            choice.reason = ChoiceReason::Windows;
            return choice;
        }
    }
    choice.code = "en";
    choice.reason = ChoiceReason::Default; //-V1048
    return choice;
}

} // namespace KaiwaUI::Lang
