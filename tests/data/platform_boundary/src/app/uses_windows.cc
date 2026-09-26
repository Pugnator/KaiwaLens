// Planted: an OS header and two Win32 identifiers outside the boundary.
#include <windows.h>

bool grab(HWND window)
{
    return RegisterHotKey(window, 1, 0, 0x41) != 0;
}
