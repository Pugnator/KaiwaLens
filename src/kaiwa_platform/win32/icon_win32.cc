/// @file icon_win32.cc
/// @brief The application's icon on its windows, from the executable's own
/// resources - moved from kotoba_app's main.cc (spec 026 T024).
///
/// Both sizes, on the window and on its class: the small one for the title
/// bar, the large one for Alt+Tab and the taskbar. KaiwaLens used to set
/// only the small one, so its card showed GLFW's generic icon in Alt+Tab;
/// it now gets the game's full treatment.

#include "kaiwa/platform/icon.hh"
#include "win32_internal.hh"

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>

namespace Kaiwa::Platform::Icon
{

void apply(GLFWwindow *window)
{
    if (window == nullptr)
    {
        return;
    }
    HWND hwnd = glfwGetWin32Window(window);
    HINSTANCE instance = GetModuleHandleW(nullptr);
    if (auto big = static_cast<HICON>(
            LoadImageW(instance, MAKEINTRESOURCEW(Win32::kAppIconResource), IMAGE_ICON, 32, 32, LR_DEFAULTCOLOR)))
    {
        SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
        SetClassLongPtrW(hwnd, GCLP_HICON, reinterpret_cast<LONG_PTR>(big));
    }
    if (auto smallIcon = static_cast<HICON>(
            LoadImageW(instance, MAKEINTRESOURCEW(Win32::kAppIconResource), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR)))
    {
        SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smallIcon));
        SetClassLongPtrW(hwnd, GCLP_HICONSM, reinterpret_cast<LONG_PTR>(smallIcon));
    }
}

} // namespace Kaiwa::Platform::Icon
