/// @file lang_table.hh
/// @brief Interface languages as data: parsing, plural rules, placeholders,
///        the pseudo-language, the fallback chain, release status and the
///        choice of language (spec 024).
///
/// Pure: no ImGui, no Win32, no settings. ui_text.cc owns the current
/// language and the platform calls; everything it decides, it decides by
/// calling in here, which is what lets cpp_tests check all of it.
///
/// Formats: specs/024-ui-localization/contracts/lang-file.md.

#pragma once

#include <cstdint>
#include <cstddef>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace KaiwaUI::Lang
{

/// Which CLDR plural rule a language follows. Added to when a language
/// needs one (research R5).
enum class PluralRule
{
    En, ///< one, other
    Ru, ///< one, few, many
};

enum class PluralCategory
{
    One,
    Few,
    Many,
    Other,
};

/// "one", "few", "many", "other".
const char *categoryName(PluralCategory category);

/// The categories a rule uses for integers, in order.
std::vector<PluralCategory> categoriesOf(PluralRule rule);

/// CLDR's integer rule. A negative n is treated as |n|.
PluralCategory category(PluralRule rule, int64_t n);

struct Diagnostic
{
    std::string file; ///< "ru/settings"
    int32_t line = 0; ///< 1-based; 0 for the file as a whole
    std::string message;
};

struct Phrase
{
    std::string text;                            ///< a plain phrase, or empty
    std::map<PluralCategory, std::string> forms; ///< a plural phrase, or empty
    std::string source;                          ///< the "# en: " line before it; translations only
    bool hasSource = false;                      ///< whether that line was there at all
    std::string area;                            ///< the file it came from
    int32_t line = 0;

    bool isPlural() const
    {
        return !forms.empty();
    }
};

struct Language
{
    std::string code; ///< "en", "ru"
    std::string name; ///< "Русский": the language's name in itself
    PluralRule rule = PluralRule::En;
    bool hasRule = false; ///< a "plural =" header was read
    std::unordered_map<std::string, Phrase> phrases;
    std::map<std::string, std::string> reviewed; ///< area -> "who, date"
    std::set<std::string> areas;                 ///< the area files present, "_language" excluded
    std::vector<std::string> neverTerms;         ///< the terms table's "never" column, lowercased
    std::vector<Diagnostic> diagnostics;
};

/// Adds one file to a language. `area` is the file name without ".lang":
/// "_language" holds the headers and the terms table, any other name holds
/// that area's phrases, whose keys must begin with "<area>.". Never throws:
/// every problem becomes a diagnostic and the rest of the file still loads.
void parseInto(Language &lang, std::string_view area, std::string_view fileText);

/// The {name} placeholders in a text, in order of first appearance.
/// {key:...} counts as the placeholder "key:..." - the tour's shortcut form.
std::vector<std::string> placeholdersOf(std::string_view text);

using Args = std::initializer_list<std::pair<std::string_view, std::string_view>>;

/// Replaces each {name} whose name is in `args` with its value. Everything
/// else - unknown names, malformed braces, '%', {key:...} - is copied as
/// written, so no translation can garble a screen (FR-004).
std::string fill(std::string_view text, Args args);

/// The same, for arguments built at runtime.
std::string fill(std::string_view text, const std::vector<std::pair<std::string, std::string>> &args);

/// The pseudo-language (research R7): letters swapped for accented
/// look-alikes, '~' padding to at least 140% of the length [H], all inside
/// '[' and ']'. Placeholders are copied untouched so they still fill.
std::string pseudo(std::string_view english);

/// What a translation's "# en: " line should say for this English phrase:
/// the text, or for a plural phrase its forms in category order joined by
/// " | ". Written as in the file, with escapes (research R18).
std::string sourceOf(const Phrase &english);

/// The fallback chain (FR-002, FR-003): the chosen language's phrase, then
/// English's, then nullptr - the caller shows the key itself.
const Phrase *resolve(const Language *chosen, const Language &english, std::string_view key);

/// Released or draft, and why (research R19, FR-027).
struct Status
{
    bool released = false;
    std::vector<std::string> missing;         ///< English keys this language lacks
    std::vector<std::string> stale;           ///< keys translated from English that has since changed
    std::vector<std::string> unreviewedAreas; ///< areas with no "reviewed =" line
    std::vector<std::string> missingAreas;    ///< English areas with no file here
    std::size_t diagnostics = 0;

    /// "released", or "draft: 12 missing, 3 stale, 2 areas unreviewed".
    std::string summary() const;
};

/// English is released by definition.
Status status(const Language &lang, const Language &english);

enum class ChoiceReason
{
    Chosen,  ///< the learner's setting
    Windows, ///< Windows' display language
    Default, ///< neither: English
};

struct Choice
{
    std::string code;
    ChoiceReason reason = ChoiceReason::Default;
    std::string note; ///< why a setting was passed over, if it was
};

/// Which language to show (data-model.md "Language choice"). A setting may
/// name any offered language; Windows' display languages are matched by
/// primary tag ("ru" of "ru-RU") against RELEASED languages only, so a
/// draft is never chosen automatically (FR-017, FR-018, FR-027).
Choice choose(std::string_view setting, const std::vector<std::string> &windowsDisplay,
              const std::vector<std::string> &offered, const std::vector<std::string> &released);

} // namespace KaiwaUI::Lang
