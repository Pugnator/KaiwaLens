/// @file icon.hpp
/// @brief The application's icon on its windows (spec 026).
#pragma once

struct GLFWwindow;

namespace Kaiwa::Platform::Icon
{

/// Give @p window the application's icon: from the executable's resources
/// on Windows, from the PNGs built into the binary elsewhere.
void apply(GLFWwindow *window);

} // namespace Kaiwa::Platform::Icon
