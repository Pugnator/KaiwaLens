/// @file ui_text.hpp
/// @brief The one lookup every piece of interface text goes through
///        (spec 024, FR-001).
///
/// Screens ask for a phrase by key and get it in the current language, with
/// English and then the key itself as fallbacks. Which calls to use where -
/// and which never to use - is the table in
/// specs/024-ui-localization/contracts/ui-text-api.md, and
/// tools/check_lang.py enforces it. In short:
///
///   ImGui::TextUnformatted(tr("settings.saved"));          plain text
///   ImGui::Button(label("settings.save"));                 anything with an identity
///   fill("dictionary.no_results", {{"query", q}})          a value in a sentence
///   plural("card.lookups", n, {{"date", shortDate(t)}})    a count
///
/// Translated text is never a format string, and two phrases are never
/// joined into one sentence (research R17).
///
/// Until init() runs, everything answers in English: the game, which shares
/// some screens and is not translated, never calls it.

#pragma once

#include "lang_table.hpp"

#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace KaiwaUI::Lang
{
struct EmbeddedLanguageFile;
}

namespace KaiwaUI::Text
{

/// Reads ui.language, ui.show_draft_languages and Windows' display
/// languages, chooses, and logs the choice, why, and every draft's state
/// (FR-017, FR-018, FR-020). Call once, after the settings load and before
/// the first frame.
void init();

/// init() with its outside inputs passed in, so tests do not depend on this
/// machine's Windows or settings file.
void initFrom(std::string_view setting, const std::vector<std::string> &windowsDisplay, bool showDrafts);

/// Replaces the compiled-in language files, for tests. Also allows the
/// pseudo-language. Call initFrom() afterwards.
void useFilesForTests(const std::vector<Lang::EmbeddedLanguageFile> &files);

/// Back to the compiled-in files and English, as before any test changed
/// them: other tests read the real phrases.
void resetForTests();

/// A phrase key held for later - in a variable, a table, a status - rather
/// than looked up on the spot. It returns its argument; what it adds is
/// that tools/check_lang.py sees the key and fails the build if English
/// has no such phrase. Every stored key is written through it.
constexpr const char *key(const char *phraseKey)
{
    return phraseKey;
}

/// The key for a token the shared core reports: prefix + token
/// ("update.progress." + "dict.jmdict"). tools/check_lang.py knows the
/// core's tokens and fails the build if any has no phrase under its prefix.
std::string keyFor(std::string_view prefix, std::string_view token);

/// The phrase in the current language. The pointer stays valid until the
/// language changes: use it within the frame, never store it.
const char *tr(std::string_view key);

/// "<phrase>###<key>": the label for anything ImGui identifies by its label,
/// so its identity does not change with the language (FR-007).
const char *label(std::string_view key);

/// "<phrase>###<id>": for windows that already have a stable ID, which is
/// kept so imgui.ini still recognises them.
const char *label(std::string_view key, std::string_view id);

/// The phrase with its {placeholders} filled.
std::string fill(std::string_view key, Lang::Args args);

/// The form for n under the phrase's own language's rule, with {count} set
/// to number(n) and the other placeholders filled (FR-006).
std::string plural(std::string_view key, long long n, Lang::Args args = {});

/// Numbers as the interface language writes them: grouping and decimal
/// mark (research R17, F6).
std::string number(long long n);
std::string number(double value, int decimals);

/// Whether English (the source) has a phrase for this key.
bool has(std::string_view key);

/// "Te-Form" -> "te_form": lowercase, every run of other characters one
/// '_'. How a term the core reports in English becomes part of a key.
std::string slug(std::string_view english);

/// A term the shared core reports in English - a grammar form, a part of
/// speech - shown through the phrase `prefix + slug(english)` when there is
/// one (research R17 F11). Without one it is shown as the core gave it:
/// a value from the dictionary, or a term nobody has written a phrase for
/// yet, which is logged once so it can be.
std::string term(std::string_view prefix, std::string_view english);

/// Items joined with the language's list separator (F7).
std::string list(const std::vector<std::string> &items);

/// UTF-8 to UTF-16, for the wide Windows calls native text goes through
/// (FR-012).
std::wstring wide(std::string_view utf8);

/// Day and month, as the interface language writes them, from Windows
/// (research R11).
std::string shortDate(std::time_t when);

/// Hours and minutes, as the interface language writes them, from
/// Windows.
std::string shortTime(std::time_t when);

struct LanguageInfo
{
    std::string code;
    std::string name;          ///< in itself: "Русский"
    bool draft = false;        ///< offered only because drafts are shown (FR-027)
    std::string statusSummary; ///< "released", or what keeps it a draft
};

/// The languages that may be chosen now: English, released languages, and
/// drafts only when drafts are shown. The pseudo-language comes last in
/// development and test builds.
std::vector<LanguageInfo> available();

/// Every compiled-in language's state, offered or not.
std::vector<LanguageInfo> allLanguages();

std::string_view currentCode();

/// Switches at once (FR-019). Refuses codes that are not offered. Saving the
/// choice to ui.language is the caller's job.
bool setLanguage(std::string_view code);

/// Switches to what Windows' display language picks, as a start with
/// ui.language empty would (FR-017): Settings' "Automatic (Windows)".
/// Returns the code chosen. Saving "" to ui.language is the caller's job.
std::string followWindows();

/// The same, with Windows' display languages given (tests).
std::string followWindows(const std::vector<std::string> &windowsDisplay);

/// Goes up on every change of language. Anything that caches text compares
/// it with the value it last drew with.
std::uint32_t generation();

} // namespace KaiwaUI::Text
