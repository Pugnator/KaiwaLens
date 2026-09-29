// Planted: AppKit outside the boundary (spec 028 T012).
#include <Cocoa/Cocoa.h>

void raise(GLFWwindow *window)
{
    NSWindow *native = glfwGetCocoaWindow(window);
    [native orderFrontRegardless];
}
