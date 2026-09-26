/// @file prompt_win32.cc
/// @brief Message boxes on Windows, moved from kaiwa_app's main.cc and
/// kotoba_app's update prompts (spec 026 T024). Wide, so any language
/// survives the system code page (spec 024 FR-012).

#include "kaiwa/platform/prompt.hpp"
#include "win32_internal.hpp"

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace Kaiwa::Platform::Prompt
{

namespace
{
UINT iconOf(Kind kind)
{
    switch (kind)
    {
    case Kind::Question:
        return MB_ICONQUESTION;
    case Kind::Warning:
        return MB_ICONWARNING;
    case Kind::Error:
        return MB_ICONERROR;
    case Kind::Information:
    default:
        return MB_ICONINFORMATION;
    }
}

HWND ownerOf(GLFWwindow *owner)
{
    return owner != nullptr ? glfwGetWin32Window(owner) : nullptr;
}
} // namespace

void tell(const std::string &title, const std::string &text, Kind kind, GLFWwindow *owner)
{
    MessageBoxW(ownerOf(owner), Win32::widen(text).c_str(), Win32::widen(title).c_str(), MB_OK | iconOf(kind));
}

bool askYesNo(const std::string &title, const std::string &text, Kind kind, GLFWwindow *owner)
{
    return MessageBoxW(ownerOf(owner), Win32::widen(text).c_str(), Win32::widen(title).c_str(),
                       MB_YESNO | iconOf(kind)) == IDYES;
}

} // namespace Kaiwa::Platform::Prompt
