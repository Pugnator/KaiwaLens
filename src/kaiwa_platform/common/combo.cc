/// @file combo.cc
/// @brief Hotkey combos: the settings' grammar and each system's key codes
/// (spec 026, data-model.md "Combo").
///
/// The grammar is hotkeys.cc's parseCombo, moved here unchanged: modifiers
/// by name, one letter, digit or F1-F24, case and spaces ignored, an
/// unknown word skipped. What changed is only that the result is portable
/// instead of RegisterHotKey's arguments.

#include "kaiwa/platform/hotkeys.hh"

#include <cstdint>
#include <cctype>
#include <charconv>

namespace Kaiwa::Platform
{

std::optional<Combo> parseCombo(std::string_view text)
{
    Combo combo;
    combo.text = std::string(text);

    auto consume = [&combo](std::string_view raw)
    {
        std::string lowered;
        for (char c : raw)
        {
            if (!std::isspace(static_cast<uint8_t>(c)))
            {
                lowered.push_back(static_cast<char>(std::tolower(static_cast<uint8_t>(c))));
            }
        }
        if (lowered.empty())
        {
            return;
        }
        if (lowered == "ctrl" || lowered == "control")
        {
            combo.modifiers |= ModCtrl;
        }
        else if (lowered == "alt")
        {
            combo.modifiers |= ModAlt;
        }
        else if (lowered == "shift")
        {
            combo.modifiers |= ModShift;
        }
        else if (lowered == "win")
        {
            combo.modifiers |= ModSuper;
        }
        else if (lowered.size() == 1 && std::isalnum(static_cast<uint8_t>(lowered[0])))
        {
            combo.key = static_cast<Key>(std::toupper(static_cast<uint8_t>(lowered[0])));
        }
        else if (lowered.size() >= 2 && lowered[0] == 'f')
        {
            int32_t number = 0;
            const auto parsed = std::from_chars(lowered.data() + 1, lowered.data() + lowered.size(), number);
            if (parsed.ec == std::errc{} && number >= 1 && number <= 24)
            {
                combo.key = functionKey(number);
            }
        }
    };

    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i)
    {
        if (i == text.size() || text[i] == '+')
        {
            consume(text.substr(start, i - start));
            start = i + 1;
        }
    }
    if (combo.key == Key::None)
    {
        return std::nullopt;
    }
    return combo;
}

namespace
{
bool isLetter(Key key)
{
    const auto v = static_cast<std::uint16_t>(key);
    return v >= 'A' && v <= 'Z';
}

bool isDigit(Key key)
{
    const auto v = static_cast<std::uint16_t>(key);
    return v >= '0' && v <= '9';
}

bool isFunction(Key key)
{
    const auto v = static_cast<std::uint16_t>(key);
    return v >= static_cast<std::uint16_t>(Key::F1) && v <= static_cast<std::uint16_t>(Key::F24);
}

int32_t functionNumber(Key key)
{
    return static_cast<std::uint16_t>(key) - static_cast<std::uint16_t>(Key::F1) + 1;
}
} // namespace

uint32_t toWindowsVirtualKey(Key key)
{
    if (isLetter(key) || isDigit(key))
    {
        return static_cast<uint32_t>(key); // VK_A..VK_Z and VK_0..VK_9 are their ASCII codes
    }
    if (isFunction(key))
    {
        return 0x70u + static_cast<uint32_t>(functionNumber(key) - 1); // VK_F1..VK_F24
    }
    switch (key)
    {
    case Key::Escape:
        return 0x1B;
    case Key::Return:
        return 0x0D;
    case Key::Space:
        return 0x20;
    case Key::Tab:
        return 0x09;
    case Key::Backspace:
        return 0x08;
    case Key::Insert:
        return 0x2D;
    case Key::Delete:
        return 0x2E;
    case Key::Home:
        return 0x24;
    case Key::End:
        return 0x23;
    case Key::PageUp:
        return 0x21;
    case Key::PageDown:
        return 0x22;
    case Key::Left:
        return 0x25;
    case Key::Up:
        return 0x26;
    case Key::Right:
        return 0x27;
    case Key::Down:
        return 0x28;
    case Key::Pause:
        return 0x13;
    case Key::PrintScreen:
        return 0x2C;
    case Key::Grave:
        return 0xC0; // VK_OEM_3
    case Key::Minus:
        return 0xBD; // VK_OEM_MINUS
    case Key::Equals:
        return 0xBB; // VK_OEM_PLUS
    case Key::Comma:
        return 0xBC;
    case Key::Period:
        return 0xBE;
    case Key::Slash:
        return 0xBF; // VK_OEM_2
    case Key::Semicolon:
        return 0xBA; // VK_OEM_1
    case Key::Quote:
        return 0xDE; // VK_OEM_7
    case Key::LBracket:
        return 0xDB; // VK_OEM_4
    case Key::RBracket:
        return 0xDD; // VK_OEM_6
    case Key::Backslash:
        return 0xDC; // VK_OEM_5
    default:
        return 0;
    }
}

uint32_t toX11Keysym(Key key)
{
    if (isLetter(key))
    {
        // X grabs by keycode, found through the UNSHIFTED keysym: XK_x.
        return static_cast<uint32_t>(std::tolower(static_cast<int32_t>(key)));
    }
    if (isDigit(key))
    {
        return static_cast<uint32_t>(key); // XK_0..XK_9 are ASCII
    }
    if (isFunction(key))
    {
        return 0xFFBEu + static_cast<uint32_t>(functionNumber(key) - 1); // XK_F1..XK_F24
    }
    switch (key)
    {
    case Key::Escape:
        return 0xFF1B;
    case Key::Return:
        return 0xFF0D;
    case Key::Space:
        return 0x20;
    case Key::Tab:
        return 0xFF09;
    case Key::Backspace:
        return 0xFF08;
    case Key::Insert:
        return 0xFF63;
    case Key::Delete:
        return 0xFFFF;
    case Key::Home:
        return 0xFF50;
    case Key::End:
        return 0xFF57;
    case Key::PageUp:
        return 0xFF55;
    case Key::PageDown:
        return 0xFF56;
    case Key::Left:
        return 0xFF51;
    case Key::Up:
        return 0xFF52;
    case Key::Right:
        return 0xFF53;
    case Key::Down:
        return 0xFF54;
    case Key::Pause:
        return 0xFF13;
    case Key::PrintScreen:
        return 0xFF61; // XK_Print
    case Key::Grave:
        return 0x60;
    case Key::Minus:
        return 0x2D;
    case Key::Equals:
        return 0x3D;
    case Key::Comma:
        return 0x2C;
    case Key::Period:
        return 0x2E;
    case Key::Slash:
        return 0x2F;
    case Key::Semicolon:
        return 0x3B;
    case Key::Quote:
        return 0x27;
    case Key::LBracket:
        return 0x5B;
    case Key::RBracket:
        return 0x5D;
    case Key::Backslash:
        return 0x5C;
    default:
        return 0;
    }
}

uint32_t toMacKeyCode(Key key)
{
    // kVK_ANSI_*: a key's place on a US keyboard, in HIToolbox's Events.h.
    // Letters and digits sit where the keyboard puts them, not in order.
    static constexpr uint32_t kLetters[26] = {0x00, 0x0B, 0x08, 0x02, 0x0E, 0x03, 0x05, 0x04, 0x22,
                                              0x26, 0x28, 0x25, 0x2E, 0x2D, 0x1F, 0x23, 0x0C, 0x0F,
                                              0x01, 0x11, 0x20, 0x09, 0x0D, 0x07, 0x10, 0x06};
    static constexpr uint32_t kDigits[10] = {0x1D, 0x12, 0x13, 0x14, 0x15, 0x17, 0x16, 0x1A, 0x1C, 0x19};
    // kVK_F1..kVK_F20; a Mac keyboard stops there.
    static constexpr uint32_t kFunctions[20] = {0x7A, 0x78, 0x63, 0x76, 0x60, 0x61, 0x62, 0x64, 0x65, 0x6D,
                                                0x67, 0x6F, 0x69, 0x6B, 0x71, 0x6A, 0x40, 0x4F, 0x50, 0x5A};
    if (isLetter(key))
    {
        return kLetters[static_cast<int32_t>(key) - 'A'];
    }
    if (isDigit(key))
    {
        return kDigits[static_cast<int32_t>(key) - '0'];
    }
    if (isFunction(key))
    {
        const int32_t n = functionNumber(key);
        return n <= 20 ? kFunctions[n - 1] : kNoMacKey;
    }
    switch (key)
    {
    case Key::Escape:
        return 0x35;
    case Key::Return:
        return 0x24;
    case Key::Space:
        return 0x31;
    case Key::Tab:
        return 0x30;
    case Key::Backspace:
        return 0x33; // kVK_Delete: the key above Return
    case Key::Insert:
        return 0x72; // kVK_Help, where a Mac keyboard has Insert
    case Key::Delete:
        return 0x75; // kVK_ForwardDelete
    case Key::Home:
        return 0x73;
    case Key::End:
        return 0x77;
    case Key::PageUp:
        return 0x74;
    case Key::PageDown:
        return 0x79;
    case Key::Left:
        return 0x7B;
    case Key::Right:
        return 0x7C;
    case Key::Down:
        return 0x7D;
    case Key::Up:
        return 0x7E;
    case Key::Grave:
        return 0x32;
    case Key::Minus:
        return 0x1B;
    case Key::Equals:
        return 0x18;
    case Key::Comma:
        return 0x2B;
    case Key::Period:
        return 0x2F;
    case Key::Slash:
        return 0x2C;
    case Key::Semicolon:
        return 0x29;
    case Key::Quote:
        return 0x27;
    case Key::LBracket:
        return 0x21;
    case Key::RBracket:
        return 0x1E;
    case Key::Backslash:
        return 0x2A;
    default:
        return kNoMacKey; // Pause, Print Screen, F21-F24: no such keys
    }
}

uint32_t toMacModifiers(std::uint8_t modifiers)
{
    // Carbon's Events.h: cmdKey, shiftKey, optionKey, controlKey.
    uint32_t mask = 0;
    mask |= (modifiers & ModSuper) ? 0x0100u : 0u;
    mask |= (modifiers & ModShift) ? 0x0200u : 0u;
    mask |= (modifiers & ModAlt) ? 0x0800u : 0u;
    mask |= (modifiers & ModCtrl) ? 0x1000u : 0u;
    return mask;
}

std::string toMacDisplay(const Combo &combo)
{
    // The names printed on a Mac keyboard, in Apple's order. Not the symbols
    // (⌃ ⌥): the interface's fonts have none of them, and the shortcut on the
    // tour's button came out as boxes (2026-09-30).
    std::string out;
    const auto add = [&out](const std::string &part) { out += out.empty() ? part : "+" + part; };
    if (combo.modifiers & ModCtrl)
    {
        add("Control");
    }
    if (combo.modifiers & ModAlt)
    {
        add("Option");
    }
    if (combo.modifiers & ModShift)
    {
        add("Shift");
    }
    if (combo.modifiers & ModSuper)
    {
        add("Command");
    }
    if (isLetter(combo.key) || isDigit(combo.key))
    {
        add(std::string(1, static_cast<char>(combo.key)));
        return out;
    }
    if (isFunction(combo.key))
    {
        add("F" + std::to_string(functionNumber(combo.key)));
        return out;
    }
    switch (combo.key)
    {
    case Key::Escape:
        add("Esc");
        break;
    case Key::Return:
        add("Return");
        break;
    case Key::Space:
        add("Space");
        break;
    case Key::Tab:
        add("Tab");
        break;
    case Key::Backspace:
        add("Delete"); // the key above Return is labelled "delete" on a Mac
        break;
    case Key::Delete:
        add("Forward Delete");
        break;
    case Key::Left:
        add("Left Arrow");
        break;
    case Key::Right:
        add("Right Arrow");
        break;
    case Key::Up:
        add("Up Arrow");
        break;
    case Key::Down:
        add("Down Arrow");
        break;
    case Key::PageUp:
        add("Page Up");
        break;
    case Key::PageDown:
        add("Page Down");
        break;
    case Key::Home:
        add("Home");
        break;
    case Key::End:
        add("End");
        break;
    default:
        // Punctuation and the rest: as the settings wrote it.
        return combo.text.empty() ? out : combo.text;
    }
    return out;
}

std::string toPortalTrigger(const Combo &combo)
{
    // The XDG shortcuts specification's order and names: CTRL, ALT, SHIFT,
    // LOGO, then the key as its xkb keysym name.
    std::string out;
    auto add = [&out](const char *part)
    {
        if (!out.empty())
        {
            out += '+';
        }
        out += part;
    };
    if (combo.modifiers & ModCtrl)
    {
        add("CTRL");
    }
    if (combo.modifiers & ModAlt)
    {
        add("ALT");
    }
    if (combo.modifiers & ModShift)
    {
        add("SHIFT");
    }
    if (combo.modifiers & ModSuper)
    {
        add("LOGO");
    }
    std::string key;
    if (isLetter(combo.key))
    {
        key = std::string(1, static_cast<char>(std::tolower(static_cast<int32_t>(combo.key))));
    }
    else if (isDigit(combo.key))
    {
        key = std::string(1, static_cast<char>(combo.key));
    }
    else if (isFunction(combo.key))
    {
        key = "F" + std::to_string(functionNumber(combo.key));
    }
    else
    {
        switch (combo.key)
        {
        case Key::Escape:
            key = "Escape";
            break;
        case Key::Return:
            key = "Return";
            break;
        case Key::Space:
            key = "space";
            break;
        default:
            key = "";
            break;
        }
    }
    add(key.c_str());
    return out;
}

} // namespace Kaiwa::Platform
