/**
 * @file tour_script.hpp
 * @brief What the focus tour says, and what each step waits for (spec 023).
 *        Pure data: no window, no settings.
 *
 * Captions are written in the interface's own words (FR-021). Shortcuts
 * are never written here - a caption says `{key:hotkeys.capture}` and the
 * controller fills in the binding the learner actually has (FR-007).
 */

#pragma once

#include "tour_model.hpp"

#include <string_view>
#include <vector>

namespace Tour
{

/// The anchor names, shared by the steps that light them and the surfaces
/// that report them, so the two cannot drift apart by a typo.
namespace Anchor
{
inline constexpr std::string_view PracticePage = "practice.page";
inline constexpr std::string_view PracticeLine = "practice.line";
inline constexpr std::string_view OcrPopups = "ocr.popups";
inline constexpr std::string_view CardWindow = "card.window";
inline constexpr std::string_view CardMeanings = "card.meanings";
inline constexpr std::string_view CardPitch = "card.pitch";
inline constexpr std::string_view CardKanjiPage = "card.kanji_page";
inline constexpr std::string_view CardExamplesPage = "card.examples_page";
inline constexpr std::string_view CardHearIt = "card.hear_it";
inline constexpr std::string_view WatchStrip = "watch.strip";
inline constexpr std::string_view DictionarySearch = "dictionary.search";
inline constexpr std::string_view SettingsTheme = "settings.theme";
inline constexpr std::string_view SettingsStrip = "settings.strip";
inline constexpr std::string_view SettingsCorpus = "settings.corpus";
inline constexpr std::string_view SettingsHotkeys = "settings.hotkeys";
inline constexpr std::string_view TrayIcon = "tray.icon";
} // namespace Anchor

/// Every anchor a step may name (contracts/focus-tour.md §1).
const std::vector<std::string_view> &knownAnchors();

/// Every setting a `{key:...}` placeholder may name, with the default a
/// caption falls back to when the setting is missing.
struct KnownKey
{
    std::string_view setting;
    std::string_view fallback;
};
const std::vector<KnownKey> &knownKeys();

/// The whole tour, chapters in order.
std::vector<Chapter> script();

} // namespace Tour
