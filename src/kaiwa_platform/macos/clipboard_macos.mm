/// @file clipboard_macos.mm
/// @brief The clipboard on macOS, until copies can be watched (spec 028
/// T011). Reading it is real - GLFW reads the general pasteboard - but
/// nothing says when another application copies: no ClipboardChanged is
/// ever posted. Replaced by NSPasteboard's changeCount, polled (T039).

#include "kaiwa/platform/clipboard.hh"
#include "macos_internal.hh"

#include <GLFW/glfw3.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "watching for copies arrives on macOS with spec 028 T039";
}

namespace Clipboard
{
void watch(bool on)
{
    if (on)
    {
        LOG_INFO("Clipboard: {}\n", kReason);
    }
}

std::string text()
{
    const char *text = glfwGetClipboardString(nullptr);
    return text != nullptr ? std::string(text) : std::string();
}

ServiceState state()
{
    return ServiceState::Unavailable;
}
} // namespace Clipboard

ServiceChoice MacOS::clipboardChoice()
{
    return {"Clipboard", "glfw-read-only", Clipboard::state(), kReason};
}

} // namespace Kaiwa::Platform
