/// @file annotator.hh
/// @brief Lens Mode (spec 068, contracts/annotation.md): what the engine says
/// of one line of the screen, from the calls the strip, the capture popups and
/// the card already make. No Japanese rule of its own (AGENTS.md).
#pragma once

#include "familiarity.hh"
#include "screen_text/lens_layout.hh"

#include <cstdint>
#include <string>

namespace Kaiwa::ScreenText
{

/// How the readings are written, as the strip writes them (Settings).
struct ReadingStyle
{
    std::string mode = "kana";      ///< strip.reading_mode
    std::string coverage = "kanji"; ///< strip.reading_coverage
};

/// The words of @p text with their readings, familiarity and part of speech,
/// and the grammar patterns across it. On the Local lane only (KaiwaUI::Tasks):
/// it enters the dictionaries, the lookup log and Lua. Never throws; a line
/// the dictionary cannot be reached for comes back with no words.
AnnotatedLine annotate(uint64_t lineId, const std::string &text, const KaiwaUI::FamiliarityRule &rule,
                       const ReadingStyle &style);

} // namespace Kaiwa::ScreenText
