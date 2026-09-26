/// @file ui_text.cc
/// @brief The interface text lookup (spec 024). See ui_text.hpp.

#include "ui_text.hpp"

#include "lang_catalog.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"

#include "kaiwa/platform/locale.hpp"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <iterator>
#include <map>
#include <mutex>
#include <set>
#include <unordered_map>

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

// UTF-8 to the wide strings the Windows-only callers still hand to the
// system (message boxes, the tour's native windows) and back: plain C++, so
// this file names no system (spec 026 T022). UTF-16 where wchar_t is 16
// bits, surrogate pairs and all; UTF-32 where it is 32.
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
        if constexpr (sizeof(wchar_t) == 2)
        {
            if (cp >= 0x10000)
            {
                cp -= 0x10000;
                out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
                out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
                i += static_cast<std::size_t>(len);
                continue;
            }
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
    for (std::size_t i = 0; i < wide.size(); ++i)
    {
        char32_t cp = static_cast<char32_t>(wide[i]);
        if constexpr (sizeof(wchar_t) == 2)
        {
            if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < wide.size())
            {
                const auto low = static_cast<char32_t>(wide[i + 1]);
                if (low >= 0xDC00 && low <= 0xDFFF)
                {
                    cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                    ++i;
                }
            }
        }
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

/// The learner's display languages, most preferred first: "ru-RU",
/// "en-US" - the display language, not the formats one (research R10).
static std::vector<std::string> windowsDisplayLanguages()
{
    return Kaiwa::Platform::Locale::uiLanguages();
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
    return Kaiwa::Platform::Locale::formatNumber(currentCode(), std::to_string(n), 0);
}

std::string number(double value, int decimals)
{
    decimals = std::clamp(decimals, 0, 9);
    char digits[64] = {};
    std::snprintf(digits, sizeof digits, "%.*f", decimals, value);
    return Kaiwa::Platform::Locale::formatNumber(currentCode(), digits, decimals);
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

std::string shortDate(std::time_t when)
{
    return Kaiwa::Platform::Locale::shortDate(currentCode(), when);
}

std::string shortTime(std::time_t when)
{
    return Kaiwa::Platform::Locale::shortTime(currentCode(), when);
}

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
