/// @file prompt.hpp
/// @brief A message that must be answered before anything else happens:
/// "already running", "install the update?" (spec 026).
#pragma once

#include <string>

struct GLFWwindow;

namespace Kaiwa::Platform::Prompt
{

enum class Kind
{
    Information,
    Question,
    Warning,
    Error
};

/// Tell, with one button to acknowledge. @p owner, when given, is the
/// window the message belongs to.
void tell(const std::string &title, const std::string &text, Kind kind, GLFWwindow *owner = nullptr);

/// Ask yes or no; true for yes.
bool askYesNo(const std::string &title, const std::string &text, Kind kind, GLFWwindow *owner = nullptr);

} // namespace Kaiwa::Platform::Prompt
