/// @file ui_text.cc
/// @brief The interface text lookup (spec 024). See ui_text.hpp.

#include "ui_text.hpp"

#include "lang_catalog.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"

#ifdef _WIN32
#include <windows.h>
#else
#include <cstdlib>
#include <ctime>
#endif

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

#ifndef LOCALE_SMONTHDAY
#define LOCALE_SMONTHDAY 0x00000078 // the locale's month-and-day picture ("MMMM d", "d MMMM")
#endif

namespace KaiwaUI::Text
{

namespace
{

constexpr std::string_view kPseudo = "pseudo";

#if defined(KAIWA_APP_DEBUG) || defined(KAIWA_UI_TESTS)
constexpr bool kPseudoBuild = true;
#else
constexpr bool kPseudoBuild = false;
#endif

struct State
{
    std::mutex mutex;
    bool loaded = false;
    bool pseudoAllowed = kPseudoBuild;
    std::vector<Lang::EmbeddedLanguageFile> testFiles; ///< replaces the catalogue when not empty
    bool useTestFiles = false;

    std::vector<Lang::Language> languages; ///< English first
    std::vector<Lang::Status> statuses;    ///< parallel to languages
    bool showDrafts = false;

    std::size_t current = 0; ///< index into languages
    bool pseudo = false;     ///< the pseudo-language, derived from English
    std::uint32_t generation = 0;

    /// tr() results that are not stored in a Phrase: pseudo texts and keys
    /// shown for missing phrases. Node-based, so pointers survive inserts.
    std::unordered_map<std::string, std::string> textCache;
    std::unordered_map<std::string, std::string> labelCache;
    std::set<std::string> reportedMissing;
};

State &state()
{
    static State s;
    return s;
}

const Lang::Language &english(const State &s)
{
    return s.languages.front();
}

/// Parses the files into languages, English first. Called with the lock held.
void load(State &s)
{
    const auto started = std::chrono::steady_clock::now();
    s.languages.clear();
    s.statuses.clear();

    std::vector<Lang::EmbeddedLanguageFile> files;
    if (s.useTestFiles)
    {
        files = s.testFiles;
    }
    else
    {
        files.assign(Lang::kEmbeddedLanguageFiles, Lang::kEmbeddedLanguageFiles + Lang::kEmbeddedLanguageFileCount);
    }
    // "_language" sorts before every area name, so each language's headers -
    // its plural rule above all - are read before its phrases.
    std::sort(files.begin(), files.end(),
              [](const auto &a, const auto &b)
              {
                  const int byCode = std::string_view(a.code).compare(b.code);
                  return byCode != 0 ? byCode < 0 : std::string_view(a.area) < std::string_view(b.area);
              });

    std::map<std::string, Lang::Language> byCode;
    for (const auto &file : files)
    {
        Lang::Language &lang = byCode[file.code];
        lang.code = file.code;
        Lang::parseInto(lang, file.area, std::string_view(file.data, file.size));
    }
    if (!byCode.count("en"))
    {
        Lang::Language en;
        en.code = "en";
        en.name = "English";
        byCode.emplace("en", std::move(en));
        Log::get().log(TraceSeverity::error,
                       "Interface text: no English files are built in; every phrase will show as its key\n");
    }
    s.languages.push_back(std::move(byCode.at("en")));
    byCode.erase("en");
    for (auto &[code, lang] : byCode)
    {
        s.languages.push_back(std::move(lang));
    }
    for (const auto &lang : s.languages)
    {
        s.statuses.push_back(Lang::status(lang, english(s)));
        for (const auto &d : lang.diagnostics)
        {
            Log::get().log(TraceSeverity::warning, "Interface text: {}.lang:{}: {}\n", d.file, d.line, d.message);
        }
    }
    s.current = 0;
    s.pseudo = false;
    s.loaded = true;

    const auto ms = std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() - started);
    LOG_INFO("Interface text: {} language(s), {} English phrases, parsed in {:.2f} ms\n", s.languages.size(),
             english(s).phrases.size(), ms.count() / 1000.0);
}

void ensureLoaded(State &s)
{
    if (!s.loaded)
    {
        load(s);
    }
}

bool isOffered(const State &s, std::size_t index)
{
    return s.statuses[index].released || s.showDrafts;
}

std::vector<std::string> offeredCodes(const State &s)
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < s.languages.size(); ++i)
    {
        if (isOffered(s, i))
        {
            out.push_back(s.languages[i].code);
        }
    }
    if (s.showDrafts && s.pseudoAllowed)
    {
        out.emplace_back(kPseudo);
    }
    return out;
}

std::vector<std::string> releasedCodes(const State &s)
{
    std::vector<std::string> out;
    for (std::size_t i = 0; i < s.languages.size(); ++i)
    {
        if (s.statuses[i].released)
        {
            out.push_back(s.languages[i].code);
        }
    }
    return out;
}

std::string currentCodeLocked(const State &s)
{
    return s.pseudo ? std::string(kPseudo) : s.languages[s.current].code;
}

/// Switches without checking what is offered. Called with the lock held.
void select(State &s, std::string_view code)
{
    s.pseudo = code == kPseudo;
    s.current = 0;
    for (std::size_t i = 0; i < s.languages.size() && !s.pseudo; ++i)
    {
        if (s.languages[i].code == code)
        {
            s.current = i;
        }
    }
    s.textCache.clear();
    s.labelCache.clear();
    ++s.generation;
}

/// The phrase for a key in the current language, and the language it came
/// from (English when the current one lacks it). nullptr when English lacks
/// it too.
const Lang::Phrase *find(State &s, std::string_view key, const Lang::Language **from)
{
    const Lang::Language *chosen = s.pseudo || s.current == 0 ? nullptr : &s.languages[s.current];
    const Lang::Phrase *phrase = Lang::resolve(chosen, english(s), key);
    if (from != nullptr)
    {
        *from =
            chosen != nullptr && phrase != nullptr && chosen->phrases.count(std::string(key)) ? chosen : &english(s);
    }
    if (phrase == nullptr && s.reportedMissing.insert(std::string(key)).second)
    {
        Log::get().log(TraceSeverity::warning, "Interface text: no phrase '{}' in English either; the key is shown\n",
                       key);
    }
    return phrase;
}

/// The text of a plain phrase, or of the phrase's "other"-most form when it
/// was asked for without a count. Called with the lock held.
const char *trLocked(State &s, std::string_view key)
{
    const Lang::Phrase *phrase = find(s, key, nullptr);
    if (phrase == nullptr)
    {
        return s.textCache.try_emplace(std::string(key), std::string(key)).first->second.c_str();
    }
    const std::string &text = phrase->isPlural() ? phrase->forms.rbegin()->second : phrase->text;
    if (!s.pseudo)
    {
        return text.c_str();
    }
    auto found = s.textCache.find(std::string(key));
    if (found == s.textCache.end())
    {
        found = s.textCache.emplace(std::string(key), Lang::pseudo(text)).first;
    }
    return found->second.c_str();
}

#ifdef _WIN32
std::wstring widen(std::string_view utf8)
{
    if (utf8.empty())
    {
        return {};
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    std::wstring out(static_cast<std::size_t>(n > 0 ? n : 0), L'\0');
    if (n > 0)
    {
        MultiByteToWideChar(CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), n);
    }
    return out;
}

std::string narrow(std::wstring_view wide)
{
    if (wide.empty())
    {
        return {};
    }
    const int n =
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0, nullptr, nullptr);
    std::string out(static_cast<std::size_t>(n > 0 ? n : 0), '\0');
    if (n > 0)
    {
        WideCharToMultiByte(CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()), out.data(), n, nullptr, nullptr);
    }
    return out;
}

#else
// Spec 026 T002: a portable stand-in with the same contracts until the
// platform's Locale service takes these over (T022 on Windows, T041 on
// Linux). wchar_t is UTF-32 here, so a code point is one unit.
std::wstring widen(std::string_view utf8)
{
    std::wstring out;
    out.reserve(utf8.size());
    for (std::size_t i = 0; i < utf8.size();)
    {
        const auto b = static_cast<unsigned char>(utf8[i]);
        const int len = b < 0x80 ? 1 : (b >> 5) == 0x6 ? 2 : (b >> 4) == 0xE ? 3 : (b >> 3) == 0x1E ? 4 : 1;
        char32_t cp = len == 1 ? b : len == 2 ? (b & 0x1F) : len == 3 ? (b & 0x0F) : (b & 0x07);
        for (int k = 1; k < len && i + k < utf8.size(); ++k)
        {
            cp = (cp << 6) | (static_cast<unsigned char>(utf8[i + k]) & 0x3F);
        }
        out.push_back(static_cast<wchar_t>(cp));
        i += static_cast<std::size_t>(len);
    }
    return out;
}

std::string narrow(std::wstring_view wide)
{
    std::string out;
    out.reserve(wide.size());
    for (const wchar_t w : wide)
    {
        const auto cp = static_cast<char32_t>(w);
        if (cp < 0x80)
        {
            out.push_back(static_cast<char>(cp));
        }
        else if (cp < 0x800)
        {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else if (cp < 0x10000)
        {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
        else
        {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }
    return out;
}
#endif

/// The Windows locale whose number and date conventions the interface
/// language follows. The pseudo-language borrows English's.
std::wstring localeFor(std::string_view code)
{
    static const std::map<std::string, std::wstring, std::less<>> kRegions = {
        {"en", L"en-US"}, {"ru", L"ru-RU"}, {"uk", L"uk-UA"}, {"pl", L"pl-PL"}, {"de", L"de-DE"},
    };
    if (code == kPseudo)
    {
        return L"en-US";
    }
    const auto found = kRegions.find(code);
    return found != kRegions.end() ? found->second : widen(code);
}

#ifdef _WIN32
std::wstring localeInfo(const std::wstring &locale, LCTYPE type, const wchar_t *fallback)
{
    wchar_t buffer[32] = {};
    return GetLocaleInfoEx(locale.c_str(), type, buffer, 32) > 0 ? std::wstring(buffer) : std::wstring(fallback);
}

/// "3;0" -> 3, "3;2;0" -> 32: NUMBERFMTW's encoding of LOCALE_SGROUPING.
UINT groupingOf(const std::wstring &text)
{
    UINT value = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const wchar_t c = text[i];
        if (c >= L'0' && c <= L'9')
        {
            const bool lastZero = c == L'0' && i + 1 == text.size() && i > 0;
            if (!lastZero)
            {
                value = value * 10 + static_cast<UINT>(c - L'0');
            }
        }
    }
    return value == 0 ? 3 : value;
}

std::string formatNumber(const std::wstring &locale, const std::wstring &digits, int decimals)
{
    const std::wstring decimal = localeInfo(locale, LOCALE_SDECIMAL, L".");
    const std::wstring thousand = localeInfo(locale, LOCALE_STHOUSAND, L",");
    const std::wstring grouping = localeInfo(locale, LOCALE_SGROUPING, L"3;0");
    const std::wstring negative = localeInfo(locale, LOCALE_INEGNUMBER, L"1");

    NUMBERFMTW fmt{};
    fmt.NumDigits = static_cast<UINT>(decimals);
    fmt.LeadingZero = 1;
    fmt.Grouping = groupingOf(grouping);
    fmt.lpDecimalSep = const_cast<wchar_t *>(decimal.c_str());
    fmt.lpThousandSep = const_cast<wchar_t *>(thousand.c_str());
    fmt.NegativeOrder = static_cast<UINT>(negative.empty() ? 1 : negative[0] - L'0');

    wchar_t buffer[96] = {};
    if (GetNumberFormatEx(locale.c_str(), 0, digits.c_str(), &fmt, buffer, 96) <= 0)
    {
        return narrow(digits);
    }
    return narrow(buffer);
}
#else
/// The separators Windows gives each shipped interface language's locale:
/// en-US 1,234.5; ru-RU, uk-UA and pl-PL 1 234,5 (a no-break space); de-DE
/// 1.234,5. Groups of three; a leading minus.
std::string formatNumber(const std::wstring &locale, const std::wstring &digits, int decimals)
{
    const std::string code = narrow(locale).substr(0, 2);
    const bool comma = code == "ru" || code == "uk" || code == "pl" || code == "de";
    const std::string decimal = comma ? "," : ".";
    const std::string thousand = code == "de" ? "." : comma ? "\xC2\xA0" : ",";

    std::string text = narrow(digits);
    std::string sign;
    if (!text.empty() && text[0] == '-')
    {
        sign = "-";
        text.erase(0, 1);
    }
    const std::size_t dot = text.find('.');
    std::string whole = text.substr(0, dot);
    std::string fraction = dot == std::string::npos ? "" : text.substr(dot + 1);
    fraction.resize(static_cast<std::size_t>(std::max(decimals, 0)), '0');

    std::string grouped;
    for (std::size_t i = 0; i < whole.size(); ++i)
    {
        if (i > 0 && (whole.size() - i) % 3 == 0)
        {
            grouped += thousand;
        }
        grouped += whole[i];
    }
    return sign + grouped + (fraction.empty() ? "" : decimal + fraction);
}
#endif

} // namespace

void useFilesForTests(const std::vector<Lang::EmbeddedLanguageFile> &files)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.testFiles = files;
    s.useTestFiles = true;
    s.pseudoAllowed = true;
    s.loaded = false;
}

void resetForTests()
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.testFiles.clear();
    s.useTestFiles = false;
    s.pseudoAllowed = kPseudoBuild;
    s.showDrafts = false;
    s.loaded = false;
    s.textCache.clear();
    s.labelCache.clear();
    ++s.generation;
}

void initFrom(std::string_view setting, const std::vector<std::string> &windowsDisplay, bool showDrafts)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    load(s);
    s.showDrafts = showDrafts;

    const Lang::Choice choice = Lang::choose(setting, windowsDisplay, offeredCodes(s), releasedCodes(s));
    select(s, choice.code);

    std::string windows;
    for (const auto &tag : windowsDisplay)
    {
        windows += (windows.empty() ? "" : ", ") + tag;
    }
    const char *why = choice.reason == Lang::ChoiceReason::Chosen    ? "chosen in Settings"
                      : choice.reason == Lang::ChoiceReason::Windows ? "Windows' display language"
                                                                     : "default";
    LOG_INFO("Interface language: {} ({}; Windows: {}){}{}\n", choice.code, why, windows.empty() ? "-" : windows,
             choice.note.empty() ? "" : "; ", choice.note);
    for (std::size_t i = 1; i < s.languages.size(); ++i)
    {
        LOG_INFO("Interface language {}: {}{}\n", s.languages[i].code, s.statuses[i].summary(),
                 s.statuses[i].released ? "" : (s.showDrafts ? " (offered: drafts are shown)" : " (not offered)"));
    }
}

/// Windows' display languages, most preferred first: "ru-RU", "en-US".
/// The display language, not the formats one (research R10).
static std::vector<std::string> windowsDisplayLanguages()
{
    std::vector<std::string> languages;
#ifndef _WIN32
    // Spec 026 T002 stand-in until the Locale service (T041): the POSIX
    // message-language variables, most preferred first, as "ru-RU".
    const auto add = [&languages](std::string value)
    {
        value = value.substr(0, value.find_first_of(".@"));
        if (value.empty() || value == "C" || value == "POSIX")
        {
            return;
        }
        std::replace(value.begin(), value.end(), '_', '-');
        languages.push_back(value);
    };
    if (const char *list = std::getenv("LANGUAGE"); list != nullptr && *list != '\0')
    {
        std::string all(list);
        for (std::size_t start = 0; start <= all.size();)
        {
            const std::size_t end = std::min(all.find(':', start), all.size());
            add(all.substr(start, end - start));
            start = end + 1;
        }
    }
    for (const char *name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    {
        if (const char *value = std::getenv(name); value != nullptr && *value != '\0')
        {
            add(value);
            break;
        }
    }
    return languages;
#else
    ULONG count = 0;
    ULONG size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0)
    {
        std::wstring buffer(size, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size))
        {
            // A double-NUL-terminated list: "ru-RU\0en-US\0\0".
            for (const wchar_t *p = buffer.c_str(); *p != L'\0'; p += wcslen(p) + 1)
            {
                languages.push_back(narrow(p));
            }
        }
    }
    return languages;
#endif
}

void init()
{
    const auto &settings = Settings::SettingsManager::get();
    const std::string setting = settings.getString("ui.language", "");
    bool showDrafts = settings.getBool("ui.show_draft_languages", false);
#if defined(KAIWA_APP_DEBUG) || defined(KAIWA_UI_TESTS)
    showDrafts = true;
#endif

    initFrom(setting, windowsDisplayLanguages(), showDrafts);
}

const char *tr(std::string_view key)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    return trLocked(s, key);
}

const char *label(std::string_view key, std::string_view id)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    std::string cacheKey(key);
    cacheKey += '\x1f';
    cacheKey += id;
    auto found = s.labelCache.find(cacheKey);
    if (found == s.labelCache.end())
    {
        std::string composed = trLocked(s, key);
        composed += "###";
        composed += id;
        found = s.labelCache.emplace(std::move(cacheKey), std::move(composed)).first;
    }
    return found->second.c_str();
}

const char *label(std::string_view key)
{
    return label(key, key);
}

std::string fill(std::string_view key, Lang::Args args)
{
    return Lang::fill(tr(key), args);
}

std::string plural(std::string_view key, long long n, Lang::Args args)
{
    std::string text;
    {
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        ensureLoaded(s);
        const Lang::Language *from = nullptr;
        const Lang::Phrase *phrase = find(s, key, &from);
        if (phrase == nullptr)
        {
            text = std::string(key);
        }
        else if (!phrase->isPlural())
        {
            text = phrase->text;
        }
        else
        {
            const Lang::PluralCategory wanted = Lang::category(from->rule, n);
            auto form = phrase->forms.find(wanted);
            if (form == phrase->forms.end())
            {
                form = phrase->forms.find(Lang::PluralCategory::Other);
            }
            if (form == phrase->forms.end())
            {
                form = std::prev(phrase->forms.end());
            }
            text = form->second;
        }
        if (s.pseudo && phrase != nullptr)
        {
            text = Lang::pseudo(text);
        }
    }

    const std::string count = number(n);
    std::vector<std::pair<std::string, std::string>> all;
    all.emplace_back("count", count);
    for (const auto &[name, value] : args)
    {
        all.emplace_back(std::string(name), std::string(value));
    }
    return Lang::fill(text, all);
}

std::string number(long long n)
{
    return formatNumber(localeFor(currentCode()), std::to_wstring(n), 0);
}

std::string number(double value, int decimals)
{
    decimals = std::clamp(decimals, 0, 9);
    wchar_t digits[64] = {};
    swprintf(digits, 64, L"%.*f", decimals, value);
    return formatNumber(localeFor(currentCode()), digits, decimals);
}

std::string keyFor(std::string_view prefix, std::string_view token)
{
    std::string out(prefix);
    out += token;
    return out;
}

bool has(std::string_view key)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    return english(s).phrases.count(std::string(key)) > 0;
}

std::string slug(std::string_view english)
{
    std::string out;
    bool gap = false;
    for (const char c : english)
    {
        const auto u = static_cast<unsigned char>(c);
        if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9') || (u >= 'A' && u <= 'Z'))
        {
            if (gap && !out.empty())
            {
                out += '_';
            }
            out += static_cast<char>(u >= 'A' && u <= 'Z' ? u - 'A' + 'a' : u);
            gap = false;
        }
        else
        {
            gap = true;
        }
    }
    return out;
}

std::string term(std::string_view prefix, std::string_view english)
{
    const std::string key = std::string(prefix) + slug(english);
    if (!english.empty() && has(key))
    {
        return tr(key);
    }
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!english.empty() && s.reportedMissing.insert(key).second)
    {
        LOG_INFO("Interface text: no phrase {} for the term \"{}\"; shown as given\n", key, english);
    }
    return std::string(english);
}

std::string list(const std::vector<std::string> &items)
{
    const std::string separator = tr("common.list_separator");
    std::string out;
    for (const auto &item : items)
    {
        if (!out.empty())
        {
            out += separator;
        }
        out += item;
    }
    return out;
}

std::wstring wide(std::string_view utf8)
{
    return widen(utf8);
}

#ifndef _WIN32
// Spec 026 T002 stand-in until the Locale service (T041): what Windows
// gives the shipped interface languages - en-US "September 23" and
// "3:04 PM", ru-RU "23 сентября" (the month in the genitive) and "15:04" -
// and, for any other language, the fallbacks the Windows code uses when
// the system call fails.
std::string shortDate(std::time_t when)
{
    std::tm local{};
    localtime_r(&when, &local);
    static const char *const kRussian[12] = {
        "\xD1\x8F\xD0\xBD\xD0\xB2\xD0\xB0\xD1\x80\xD1\x8F" /* января */,
        "\xD1\x84\xD0\xB5\xD0\xB2\xD1\x80\xD0\xB0\xD0\xBB\xD1\x8F" /* февраля */,
        "\xD0\xBC\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0" /* марта */,
        "\xD0\xB0\xD0\xBF\xD1\x80\xD0\xB5\xD0\xBB\xD1\x8F" /* апреля */,
        "\xD0\xBC\xD0\xB0\xD1\x8F" /* мая */,
        "\xD0\xB8\xD1\x8E\xD0\xBD\xD1\x8F" /* июня */,
        "\xD0\xB8\xD1\x8E\xD0\xBB\xD1\x8F" /* июля */,
        "\xD0\xB0\xD0\xB2\xD0\xB3\xD1\x83\xD1\x81\xD1\x82\xD0\xB0" /* августа */,
        "\xD1\x81\xD0\xB5\xD0\xBD\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* сентября */,
        "\xD0\xBE\xD0\xBA\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* октября */,
        "\xD0\xBD\xD0\xBE\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* ноября */,
        "\xD0\xB4\xD0\xB5\xD0\xBA\xD0\xB0\xD0\xB1\xD1\x80\xD1\x8F" /* декабря */};
    static const char *const kEnglish[12] = {"January", "February", "March",     "April",   "May",      "June",
                                             "July",    "August",   "September", "October", "November", "December"};
    const std::string code(currentCode());
    const int month = std::clamp(local.tm_mon, 0, 11);
    if (code == "ru")
    {
        return std::to_string(local.tm_mday) + " " + kRussian[month];
    }
    if (code == "en" || code == kPseudo)
    {
        return std::string(kEnglish[month]) + " " + std::to_string(local.tm_mday);
    }
    return std::to_string(local.tm_year + 1900) + "-" + std::to_string(local.tm_mon + 1) + "-" +
           std::to_string(local.tm_mday);
}

std::string shortTime(std::time_t when)
{
    std::tm local{};
    localtime_r(&when, &local);
    char text[16];
    const std::string code(currentCode());
    if (code == "en" || code == kPseudo)
    {
        const int hour = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
        std::snprintf(text, sizeof text, "%d:%02d %s", hour, local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
        return text;
    }
    std::snprintf(text, sizeof text, "%02d:%02d", local.tm_hour, local.tm_min);
    return text;
}
#else
std::string shortDate(std::time_t when)
{
    std::tm local{};
    localtime_s(&local, &when);
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(local.tm_year + 1900);
    st.wMonth = static_cast<WORD>(local.tm_mon + 1);
    st.wDay = static_cast<WORD>(local.tm_mday);
    st.wDayOfWeek = static_cast<WORD>(local.tm_wday);

    // The month-and-day picture, passed explicitly: the DATE_MONTHDAY flag
    // that should select it fails on Windows 10 19045 (measured 2026-09-23)
    // and the call fell back to "23.09.2026".
    const std::wstring locale = localeFor(currentCode());
    const std::wstring picture = localeInfo(locale, LOCALE_SMONTHDAY, L"");
    wchar_t buffer[80] = {};
    if ((picture.empty() || GetDateFormatEx(locale.c_str(), 0, &st, picture.c_str(), buffer, 80, nullptr) <= 0) &&
        GetDateFormatEx(locale.c_str(), DATE_SHORTDATE, &st, nullptr, buffer, 80, nullptr) <= 0)
    {
        return std::to_string(st.wYear) + "-" + std::to_string(st.wMonth) + "-" + std::to_string(st.wDay);
    }
    return narrow(buffer);
}

std::string shortTime(std::time_t when)
{
    std::tm local{};
    localtime_s(&local, &when);
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(local.tm_year + 1900);
    st.wMonth = static_cast<WORD>(local.tm_mon + 1);
    st.wDay = static_cast<WORD>(local.tm_mday);
    st.wHour = static_cast<WORD>(local.tm_hour);
    st.wMinute = static_cast<WORD>(local.tm_min);
    const std::wstring locale = localeFor(currentCode());
    wchar_t buffer[40] = {};
    if (GetTimeFormatEx(locale.c_str(), TIME_NOSECONDS, &st, nullptr, buffer, 40) <= 0)
    {
        char fallback[8];
        std::snprintf(fallback, sizeof fallback, "%02d:%02d", local.tm_hour, local.tm_min);
        return fallback;
    }
    return narrow(buffer);
}
#endif

namespace
{
std::vector<LanguageInfo> describe(State &s, bool offeredOnly)
{
    std::vector<LanguageInfo> out;
    for (std::size_t i = 0; i < s.languages.size(); ++i)
    {
        if (offeredOnly && !isOffered(s, i))
        {
            continue;
        }
        const auto &lang = s.languages[i];
        out.push_back(
            {lang.code, lang.name.empty() ? lang.code : lang.name, !s.statuses[i].released, s.statuses[i].summary()});
    }
    if (!offeredOnly || (s.showDrafts && s.pseudoAllowed))
    {
        out.push_back({std::string(kPseudo), Lang::pseudo("Pseudo-language"), true, "generated from English"});
    }
    return out;
}
} // namespace

std::vector<LanguageInfo> available()
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    return describe(s, true);
}

std::vector<LanguageInfo> allLanguages()
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    return describe(s, false);
}

std::string_view currentCode()
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    // The codes are stored in the languages, which outlive any caller's use
    // of the view until the next load; the pseudo code is a literal.
    return s.pseudo ? kPseudo : std::string_view(s.languages[s.current].code);
}

bool setLanguage(std::string_view code)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    const auto offered = offeredCodes(s);
    if (std::find(offered.begin(), offered.end(), code) == offered.end())
    {
        Log::get().log(TraceSeverity::warning,
                       "Interface language: '{}' is not offered in this build; staying with {}\n", code,
                       currentCodeLocked(s));
        return false;
    }
    const std::string before = currentCodeLocked(s);
    select(s, code);
    LOG_INFO("Interface language changed: {} -> {}\n", before, code);
    return true;
}

std::string followWindows()
{
    return followWindows(windowsDisplayLanguages());
}

std::string followWindows(const std::vector<std::string> &windowsDisplay)
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    ensureLoaded(s);
    const Lang::Choice choice = Lang::choose("", windowsDisplay, offeredCodes(s), releasedCodes(s));
    const std::string before = currentCodeLocked(s);
    select(s, choice.code);
    LOG_INFO("Interface language changed: {} -> {} (Windows' display language)\n", before, choice.code);
    return choice.code;
}

std::uint32_t generation()
{
    State &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.generation;
}

} // namespace KaiwaUI::Text
