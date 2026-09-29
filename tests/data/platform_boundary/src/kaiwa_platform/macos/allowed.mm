// The boundary itself may speak to macOS.
#include <Cocoa/Cocoa.h>

void raise(GLFWwindow *window)
{
    NSWindow *native = glfwGetCocoaWindow(window);
    [native orderFrontRegardless];
}
