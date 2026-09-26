/// @file clipboard.hpp
/// @brief Text another application copied (spec 026 R11).
#pragma once

#include "kaiwa/platform/events.hpp"

#include <string>

namespace Kaiwa::Platform::Clipboard
{

/// Post ClipboardChanged whenever any application copies, while on.
void watch(bool on);

/// The clipboard's text, UTF-8; "" when it holds none.
std::string text();

ServiceState state();

} // namespace Kaiwa::Platform::Clipboard
