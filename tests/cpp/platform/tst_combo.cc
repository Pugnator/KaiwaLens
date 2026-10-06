/**
 * @file tst_combo.cc
 * @brief Hotkey combos: the settings' grammar and each system's key codes
 * (spec 026 T009).
 *
 * The grammar is hotkeys.cc's, moved into the platform unchanged, so the
 * cases below are what "Ctrl+Alt+X" has always meant: modifiers by name,
 * one letter, digit or F1-F24, case and spaces ignored. A word it does not
 * know is skipped, as before - "Ctrl+Hyper+X" still binds Ctrl+X - and a
 * combo naming no key is not a combo.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/hotkeys.hh"

using namespace Kaiwa::Platform;

TEST(Combo, TheShippedDefaultsParse)
{
    const auto capture = parseCombo("Ctrl+Alt+X");
    ASSERT_TRUE(capture.has_value());
    EXPECT_EQ(capture->modifiers, ModCtrl | ModAlt);
    EXPECT_EQ(capture->key, static_cast<Key>('X'));
    EXPECT_EQ(capture->text, "Ctrl+Alt+X");

    for (const char *text : {"Ctrl+Alt+S", "Ctrl+Alt+G", "Ctrl+Alt+W"})
    {
        EXPECT_TRUE(parseCombo(text).has_value()) << text;
    }
}

TEST(Combo, CaseAndSpacesDoNotMatter)
{
    const auto a = parseCombo("ctrl + shift + f5");
    const auto b = parseCombo("Ctrl+Shift+F5");
    ASSERT_TRUE(a);
    ASSERT_TRUE(b);
    EXPECT_EQ(a->modifiers, b->modifiers);
    EXPECT_EQ(a->key, b->key);
    EXPECT_EQ(a->key, functionKey(5));
}

TEST(Combo, EveryModifierHasItsName)
{
    EXPECT_EQ(parseCombo("Control+A")->modifiers, ModCtrl);
    EXPECT_EQ(parseCombo("Alt+A")->modifiers, ModAlt);
    EXPECT_EQ(parseCombo("Shift+A")->modifiers, ModShift);
    EXPECT_EQ(parseCombo("Win+A")->modifiers, ModSuper);
}

TEST(Combo, DigitsAndTheWholeFunctionRowAreKeys)
{
    EXPECT_EQ(parseCombo("Alt+7")->key, static_cast<Key>('7'));
    EXPECT_EQ(parseCombo("F1")->key, Key::F1);
    EXPECT_EQ(parseCombo("F24")->key, Key::F24);
    EXPECT_EQ(functionKey(24), Key::F24);
    EXPECT_FALSE(parseCombo("F25").has_value()) << "there is no F25";
    EXPECT_FALSE(parseCombo("F0").has_value());
}

TEST(Combo, ACombinationWithoutAKeyIsNotACombo)
{
    EXPECT_FALSE(parseCombo("").has_value());
    EXPECT_FALSE(parseCombo("Ctrl+Alt").has_value());
    EXPECT_FALSE(parseCombo("+++").has_value());
}

TEST(Combo, AnUnknownWordIsSkippedAsItAlwaysWas)
{
    const auto c = parseCombo("Ctrl+Hyper+X");
    ASSERT_TRUE(c.has_value());
    EXPECT_EQ(c->modifiers, ModCtrl);
    EXPECT_EQ(c->key, static_cast<Key>('X'));
}

TEST(Combo, WindowsKeysAreTheVirtualKeyCodes)
{
    // Letters and digits are Keys by their ASCII codes (hotkeys.hh), which
    // the fixed underlying type holds though no enumerator names them.
    // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toWindowsVirtualKey(static_cast<Key>('X')), 0x58u); // 'X'
    EXPECT_EQ(toWindowsVirtualKey(static_cast<Key>('7')), 0x37u);
    // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toWindowsVirtualKey(Key::F1), 0x70u);  // VK_F1
    EXPECT_EQ(toWindowsVirtualKey(Key::F24), 0x87u); // VK_F24
    EXPECT_EQ(toWindowsVirtualKey(Key::Escape), 0x1Bu);
    EXPECT_EQ(toWindowsVirtualKey(Key::Space), 0x20u);
    EXPECT_EQ(toWindowsVirtualKey(Key::None), 0u);
}

TEST(Combo, MacKeysAreTheVirtualKeyCodesOfAUSKeyboard)
{
    // Spec 028 T029: Carbon's RegisterEventHotKey takes kVK_* codes, the
    // key's place on a US keyboard, whatever the layout.
    // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('A')), 0x00u); // kVK_ANSI_A
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('X')), 0x07u); // kVK_ANSI_X
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('S')), 0x01u);
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('G')), 0x05u);
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('W')), 0x0Du);
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('Z')), 0x06u);
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('0')), 0x1Du); // kVK_ANSI_0
    EXPECT_EQ(toMacKeyCode(static_cast<Key>('7')), 0x1Au);
    // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toMacKeyCode(Key::F1), 0x7Au);         // kVK_F1
    EXPECT_EQ(toMacKeyCode(functionKey(5)), 0x60u);  // kVK_F5
    EXPECT_EQ(toMacKeyCode(functionKey(12)), 0x6Fu); // kVK_F12
    EXPECT_EQ(toMacKeyCode(functionKey(20)), 0x5Au);
    EXPECT_EQ(toMacKeyCode(Key::Escape), 0x35u);
    EXPECT_EQ(toMacKeyCode(Key::Space), 0x31u);
    EXPECT_EQ(toMacKeyCode(Key::Return), 0x24u);
    // What a Mac keyboard does not have: F21-F24, Pause, Print Screen.
    EXPECT_EQ(toMacKeyCode(functionKey(21)), kNoMacKey);
    EXPECT_EQ(toMacKeyCode(Key::PrintScreen), kNoMacKey);
    EXPECT_EQ(toMacKeyCode(Key::None), kNoMacKey);
}

TEST(Combo, CtrlAndAltAreControlAndOptionOnAMac)
{
    // FR-014: the same physical keys as on Windows, so the defaults do not
    // collide with other applications' Command shortcuts. Carbon's masks:
    // controlKey, optionKey, shiftKey, cmdKey.
    EXPECT_EQ(toMacModifiers(ModCtrl), 0x1000u);
    EXPECT_EQ(toMacModifiers(ModAlt), 0x0800u);
    EXPECT_EQ(toMacModifiers(ModShift), 0x0200u);
    EXPECT_EQ(toMacModifiers(ModSuper), 0x0100u);
    EXPECT_EQ(toMacModifiers(ModCtrl | ModAlt), 0x1800u);
    EXPECT_EQ(toMacModifiers(ModNone), 0u);
}

TEST(Combo, EveryShippedDefaultHasAMacKey)
{
    for (const char *text : {"Ctrl+Alt+X", "Ctrl+Alt+S", "Ctrl+Alt+G", "Ctrl+Alt+W"})
    {
        const auto combo = parseCombo(text);
        ASSERT_TRUE(combo.has_value()) << text;
        EXPECT_NE(toMacKeyCode(combo->key), kNoMacKey) << text;
        EXPECT_EQ(toMacModifiers(combo->modifiers), 0x1800u) << text;
    }
}

TEST(Combo, AMacShowsShortcutsWithItsOwnKeyNames)
{
    // The names on a Mac keyboard, in Apple's order: Control, Option, Shift,
    // Command, then the key. Not the symbols: the interface's fonts lack them.
    EXPECT_EQ(toMacDisplay(*parseCombo("Ctrl+Alt+X")), "Control+Option+X");
    EXPECT_EQ(toMacDisplay(*parseCombo("Shift+Win+Ctrl+F5")), "Control+Shift+Command+F5");
    EXPECT_EQ(toMacDisplay(*parseCombo("Ctrl+7")), "Control+7");
    // The dismiss key and the card's Space: not in the settings' grammar.
    EXPECT_EQ(toMacDisplay(Combo{ModAlt, Key::Escape, {}}), "Option+Esc");
    EXPECT_EQ(toMacDisplay(Combo{ModCtrl, Key::Space, {}}), "Control+Space");
    // Plain ASCII: every font the interface uses has it.
    for (char c : toMacDisplay(*parseCombo("Shift+Win+Ctrl+Alt+F12")))
    {
        EXPECT_LT(static_cast<uint8_t>(c), 0x80u);
    }
}

TEST(Combo, X11KeysAreKeysyms)
{
    // ASCII keys, as in WindowsKeysAreTheVirtualKeyCodes.
    // NOLINTBEGIN(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toX11Keysym(static_cast<Key>('X')), 0x78ul) << "XK_x: X11 grabs by the unshifted keysym";
    EXPECT_EQ(toX11Keysym(static_cast<Key>('7')), 0x37ul); // XK_7
    // NOLINTEND(clang-analyzer-optin.core.EnumCastOutOfRange)
    EXPECT_EQ(toX11Keysym(Key::F1), 0xFFBEul);     // XK_F1
    EXPECT_EQ(toX11Keysym(Key::F24), 0xFFD5ul);    // XK_F24
    EXPECT_EQ(toX11Keysym(Key::Escape), 0xFF1Bul); // XK_Escape
    EXPECT_EQ(toX11Keysym(Key::Space), 0x20ul);    // XK_space
    EXPECT_EQ(toX11Keysym(Key::None), 0ul);
}

TEST(Combo, ThePortalGetsTheShortcutsSpecificationsSpelling)
{
    EXPECT_EQ(toPortalTrigger(*parseCombo("Ctrl+Alt+X")), "CTRL+ALT+x");
    EXPECT_EQ(toPortalTrigger(*parseCombo("Shift+F5")), "SHIFT+F5");
    EXPECT_EQ(toPortalTrigger(*parseCombo("Win+Ctrl+1")), "CTRL+LOGO+1");
}
