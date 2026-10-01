/**
 * @file tour_views.hh
 * @brief The mock set as the real drawing's input (spec 031 T020): popups
 *        over the pretend page, the pretend card, the pretend reading line.
 *        Pure: no window, no dictionary.
 *
 * The real screens build these from a capture and the dictionaries; the
 * tour builds them from tour_mock.yml, so the same drawing draws both.
 */

#pragma once

#include "card_body.hh"
#include "popup_draw.hh"
#include "reading_strip.hh"
#include "tour/tour_mock.hh"

#include <string>
#include <string_view>

namespace Tour
{

/// The words of @p line in order, the text between its tokens kept as
/// words that are not words (punctuation), so the popup reads as the line.
std::vector<PopupInteraction::Word> popupWordsOf(const MockLine &line);

/// One popup over @p line, its box at @p box (pixels, as the caller lays
/// the pretend page out).
KaiwaUI::Popups::Model popupOf(const MockLine &line, KaiwaUI::PopupHost::Rect box);

/// The mock word a popup word stands for: the token of @p line spelled
/// @p surface. Empty when none is.
std::string wordIdAt(const MockLine &line, std::string_view surface);

/// The pretend card for @p wordId, in the interface language @p language
/// (falling back to English). @p inflectionLabel is the word's inflection
/// phrase already looked up (the lang key is the mock's, the words the
/// learner's).
KaiwaUI::Card::View cardViewOf(const MockSet &set, std::string_view wordId, std::string_view language,
                               const std::string &inflectionLabel);

/// The pretend reading line for @p subtitle.
KaiwaUI::Strip::Line stripLineOf(const MockSet &set, const MockLine &subtitle);

/// @p perLanguage's text in @p language, else English, else the first.
std::string inLanguage(const PerLanguage &perLanguage, std::string_view language);

} // namespace Tour
