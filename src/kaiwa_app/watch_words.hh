#pragma once
#include "reading_strip.hh"
namespace KaiwaUI::Watch
{
std::vector<Strip::Token> tokenize(const std::string &text);

/// Distinct days @p surface was looked up, for the familiarity rule. One log,
/// opened once, on the Local lane: the strip and Lens Mode (spec 068) both ask
/// there, and only there.
int32_t distinctDaysOf(const std::string &surface);
} // namespace KaiwaUI::Watch
