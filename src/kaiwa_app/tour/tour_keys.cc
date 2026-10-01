/**
 * @file tour_keys.cc
 * @brief The learner's shortcut as a key chord (spec 031 T010). See the header.
 */

#include "tour_keys.hh"

// parseCombo only: it reads the binding's text and registers nothing
// (check_tour_isolation.py allows this one include here, for that).
#include "kaiwa/platform/hotkeys.hh"

namespace Tour
{

namespace
{
using Kaiwa::Platform::Key;

ImGuiKey keyOf(Key key)
{
    const auto code = static_cast<std::uint16_t>(key);
    if (code >= 'A' && code <= 'Z')
    {
        return static_cast<ImGuiKey>(ImGuiKey_A + (code - 'A'));
    }
    if (code >= '0' && code <= '9')
    {
        return static_cast<ImGuiKey>(ImGuiKey_0 + (code - '0'));
    }
    if (code >= static_cast<std::uint16_t>(Key::F1) && code <= static_cast<std::uint16_t>(Key::F24))
    {
        return static_cast<ImGuiKey>(ImGuiKey_F1 + (code - static_cast<std::uint16_t>(Key::F1)));
    }
    switch (key)
    {
    case Key::Escape:
        return ImGuiKey_Escape;
    case Key::Return:
        return ImGuiKey_Enter;
    case Key::Space:
        return ImGuiKey_Space;
    case Key::Insert:
        return ImGuiKey_Insert;
    case Key::Delete:
        return ImGuiKey_Delete;
    case Key::Home:
        return ImGuiKey_Home;
    case Key::End:
        return ImGuiKey_End;
    case Key::PageUp:
        return ImGuiKey_PageUp;
    case Key::PageDown:
        return ImGuiKey_PageDown;
    case Key::Left:
        return ImGuiKey_LeftArrow;
    case Key::Right:
        return ImGuiKey_RightArrow;
    case Key::Up:
        return ImGuiKey_UpArrow;
    case Key::Down:
        return ImGuiKey_DownArrow;
    case Key::Tab:
        return ImGuiKey_Tab;
    case Key::Backspace:
        return ImGuiKey_Backspace;
    case Key::Pause:
        return ImGuiKey_Pause;
    case Key::PrintScreen:
        return ImGuiKey_PrintScreen;
    case Key::Grave:
        return ImGuiKey_GraveAccent;
    case Key::Minus:
        return ImGuiKey_Minus;
    case Key::Equals:
        return ImGuiKey_Equal;
    case Key::Comma:
        return ImGuiKey_Comma;
    case Key::Period:
        return ImGuiKey_Period;
    case Key::Slash:
        return ImGuiKey_Slash;
    case Key::Semicolon:
        return ImGuiKey_Semicolon;
    case Key::Quote:
        return ImGuiKey_Apostrophe;
    case Key::LBracket:
        return ImGuiKey_LeftBracket;
    case Key::RBracket:
        return ImGuiKey_RightBracket;
    case Key::Backslash:
        return ImGuiKey_Backslash;
    default:
        return ImGuiKey_None;
    }
}
} // namespace

ImGuiKeyChord chordOf(std::string_view binding, bool macSwap)
{
    const auto combo = Kaiwa::Platform::parseCombo(binding);
    if (!combo)
    {
        return 0;
    }
    const ImGuiKey key = keyOf(combo->key);
    if (key == ImGuiKey_None)
    {
        return 0;
    }
    ImGuiKeyChord chord = key;
    using Kaiwa::Platform::ModAlt;
    using Kaiwa::Platform::ModCtrl;
    using Kaiwa::Platform::ModShift;
    using Kaiwa::Platform::ModSuper;
    if ((combo->modifiers & ModCtrl) != 0)
    {
        chord |= macSwap ? ImGuiMod_Super : ImGuiMod_Ctrl;
    }
    if ((combo->modifiers & ModSuper) != 0)
    {
        chord |= macSwap ? ImGuiMod_Ctrl : ImGuiMod_Super;
    }
    if ((combo->modifiers & ModAlt) != 0)
    {
        chord |= ImGuiMod_Alt;
    }
    if ((combo->modifiers & ModShift) != 0)
    {
        chord |= ImGuiMod_Shift;
    }
    return chord;
}

} // namespace Tour
