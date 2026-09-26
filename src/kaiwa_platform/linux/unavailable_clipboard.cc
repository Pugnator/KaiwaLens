/// @file unavailable_clipboard.cc
/// @brief The clipboard on Linux, until copies can be watched (spec 026
/// T028). Reading it is real - GLFW reads the CLIPBOARD selection - but
/// nothing says when another application copies: no ClipboardChanged is
/// ever posted. Replaced by x11_clipboard.cc (T084).

#include "kaiwa/platform/clipboard.hpp"
#include "linux_internal.hpp"

#include <GLFW/glfw3.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kReason = "watching for copies arrives with spec 026 US5 (XFixes, T084)";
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
    // GLFW 3.4 reads the selection for any window, or none.
    const char *text = glfwGetClipboardString(nullptr);
    return text != nullptr ? std::string(text) : std::string();
}

ServiceState state()
{
    return ServiceState::Unavailable;
}
} // namespace Clipboard

ServiceChoice Linux::clipboardChoice()
{
    return {"Clipboard", "glfw-read-only", Clipboard::state(), kReason};
}

} // namespace Kaiwa::Platform
