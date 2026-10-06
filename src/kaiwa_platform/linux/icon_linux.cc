/// @file icon_linux.cc
/// @brief The application's icon on its Linux windows (spec 026 T029):
/// every size built into the binary, and the window manager picks.

#include "kaiwa/platform/icon.hh"
#include "icon_embedded.hh"

#include <cstdint>
#include <GLFW/glfw3.h>

#include <vector>

namespace Kaiwa::Platform
{

void Icon::apply(GLFWwindow *window)
{
    if (window == nullptr)
    {
        return;
    }
    std::vector<GLFWimage> images;
    for (std::size_t i = 0; i < kEmbeddedIconCount; ++i)
    {
        const auto &icon = kEmbeddedIcons[i];
        images.push_back({icon.size, icon.size, const_cast<uint8_t *>(icon.rgba)});
    }
    glfwSetWindowIcon(window, static_cast<int32_t>(images.size()), images.data());
}

} // namespace Kaiwa::Platform
