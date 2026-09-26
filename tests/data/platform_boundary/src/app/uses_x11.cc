// Planted: X11 outside the boundary.
#include <X11/Xlib.h>

void grab(Display *display, Window root)
{
    XGrabKey(display, 38, 0, root, True, GrabModeAsync, GrabModeAsync);
}
