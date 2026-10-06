/// @file hotkeys.hh
/// @brief Keys that reach the application from any foreground window
/// (spec 026 R6, contracts/platform-services.md "Hotkeys").
#pragma once

#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace Kaiwa::Platform
{

/// Modifier bits of a Combo.
enum Modifier : std::uint8_t
{
    ModNone = 0,
    ModCtrl = 1,
    ModAlt = 2,
    ModShift = 4,
    ModSuper = 8
};

/// A key a combo can name. Letters and digits are their ASCII codes
/// ('A'-'Z', '0'-'9'); the rest have names below 32 or above 127 so they
/// never collide with a character.
enum class Key : std::uint16_t
{
    None = 0,
    Escape = 0x1B,
    Return = 0x0D,
    Space = 0x20,
    F1 = 0x100,
    F24 = F1 + 23,
    Insert = 0x200,
    Delete,
    Home,
    End,
    PageUp,
    PageDown,
    Left,
    Right,
    Up,
    Down,
    Tab,
    Backspace,
    Pause,
    PrintScreen,
    Grave,     ///< `
    Minus,     ///< -
    Equals,    ///< =
    Comma,     ///< ,
    Period,    ///< .
    Slash,     ///< /
    Semicolon, ///< ;
    Quote,     ///< '
    LBracket,  ///< [
    RBracket,  ///< ]
    Backslash  ///< backslash
};

/// F@p n, 1-24.
constexpr Key functionKey(int32_t n)
{
    return static_cast<Key>(static_cast<std::uint16_t>(Key::F1) + n - 1);
}

/// A hotkey as the settings write it ("Ctrl+Alt+X", "Shift+F5") and as
/// each system needs it. The grammar is hotkeys.cc's, moved unchanged.
struct Combo
{
    std::uint8_t modifiers = ModNone;
    Key key = Key::None;
    std::string text; ///< as written, for messages

    bool operator==(const Combo &) const = default;
};

/// Parse @p text; nothing when it names no key or an unknown one.
std::optional<Combo> parseCombo(std::string_view text);

/// The Windows virtual-key code for @p key; 0 when it has none.
uint32_t toWindowsVirtualKey(Key key);

/// The X11 keysym for @p key (XK_* values); 0 when it has none.
uint32_t toX11Keysym(Key key);

/// No key on a Mac keyboard: kVK_ANSI_A is 0, so 0 cannot say it.
inline constexpr uint32_t kNoMacKey = 0xFFFF;

/// The macOS virtual key code for @p key (kVK_*: its place on a US keyboard,
/// whatever the layout); kNoMacKey when a Mac keyboard has none (spec 028).
uint32_t toMacKeyCode(Key key);

/// Carbon's modifier mask for @p modifiers: Ctrl binds Control and Alt binds
/// Option, the same physical keys as on Windows; Win binds Command (FR-014).
uint32_t toMacModifiers(std::uint8_t modifiers);

/// @p combo with the names on a Mac keyboard, in Apple's order
/// ("Control+Option+X").
std::string toMacDisplay(const Combo &combo);

/// The GlobalShortcuts portal's trigger string for @p combo
/// ("CTRL+ALT+x", per the XDG shortcuts specification).
std::string toPortalTrigger(const Combo &combo);

namespace Hotkeys
{

/// Start listening. Presses arrive as HotkeyPressed events.
void start();

/// Register @p combo as hotkey @p id; false when the system refused it
/// (another application holds it) - the reason is in lastRefusal().
bool bind(int32_t id, const Combo &combo);
void unbind(int32_t id);

/// The Escape key that dismisses the popups: held only while there is
/// something to dismiss, so Escape keeps working everywhere else.
void setDismissActive(bool active, int32_t id);

/// Why the last bind() failed, in the system's words.
std::string lastRefusal();

ServiceState state();

/// Stop listening and release every key.
void stop();

} // namespace Hotkeys

} // namespace Kaiwa::Platform
