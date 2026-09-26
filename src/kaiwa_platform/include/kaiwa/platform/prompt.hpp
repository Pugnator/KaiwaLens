/// @file prompt.hpp
/// @brief A question that must be answered before anything else happens:
/// "already running", "install the update?" (spec 026).
#pragma once

#include <string>
#include <vector>

namespace Kaiwa::Platform::Prompt
{

/// Ask, and wait for the answer: the index of the button chosen, or -1
/// when the prompt was closed without one. @p buttons are already in the
/// interface language; the first is the default.
int ask(const std::string &title, const std::string &text, const std::vector<std::string> &buttons);

/// Tell, with one button to acknowledge.
void tell(const std::string &title, const std::string &text);

} // namespace Kaiwa::Platform::Prompt
