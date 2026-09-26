#include <string>

#include "lib/header.hpp"

std::string greet()
{
    return "hello";
}

float where()
{
    return ImGui::GetCursorPos().x; // ImGui's, not Win32's
}
