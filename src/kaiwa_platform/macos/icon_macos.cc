/// @file icon_macos.cc
/// @brief Window icons on macOS (spec 028 T015): nothing to do. The bundle's
/// .icns is the application's icon in the Dock and the Finder, and macOS
/// windows carry none of their own.

#include "kaiwa/platform/icon.hh"

namespace Kaiwa::Platform::Icon
{

void apply(GLFWwindow *)
{
}

} // namespace Kaiwa::Platform::Icon
