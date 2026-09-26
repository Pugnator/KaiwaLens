// The boundary itself may speak to the OS.
#include <windows.h>

bool grab(HWND window)
{
    return RegisterHotKey(window, 1, 0, 0x41) != 0;
}
