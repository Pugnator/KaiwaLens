/**
 * @file tst_richedit_hittest.cc
 * @brief Real-window Win32 tests for the popup's hit-testing layer.
 *
 * The policy tests (tst_popup_interaction.cc) prove *what* a click means once
 * a character index is known. This file proves the other half: that a real
 * RichEdit control, created and messaged the way the popups do it, turns a
 * pixel into the character index the policy expects — including the
 * EM_CHARFROMPOS POINTL calling convention that differs from plain EDIT.
 *
 * Needs an interactive desktop (window creation) and Msftedit.dll; skips
 * cleanly when either is unavailable, so headless CI stays green.
 */

#include <gtest/gtest.h>

#include "popup_interaction.hpp"
#include "popup_text.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <richedit.h>

#include <string>
#include <vector>

namespace
{
/// EM_POSFROMCHAR's x for character @p index, the way the popup reads it.
int x_(HWND edit, int index)
{
    const LRESULT packed = SendMessageW(edit, EM_POSFROMCHAR, static_cast<WPARAM>(index), 0);
    return static_cast<int>(static_cast<short>(LOWORD(packed)));
}

/// Owns a hidden RichEdit control for the duration of a test.
class RichEditFixture : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        module_ = LoadLibraryW(L"Msftedit.dll");
        if (module_ == nullptr)
        {
            GTEST_SKIP() << "Msftedit.dll unavailable";
        }

        // Off-screen, never activated — same flags family as the real popups.
        host_ = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, -4000, -4000, 400, 120,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        if (host_ == nullptr)
        {
            GTEST_SKIP() << "No desktop session — cannot create windows";
        }

        edit_ = CreateWindowExW(0, L"RichEdit50W", L"", WS_CHILD | ES_READONLY | ES_MULTILINE, 0, 0, 400, 120, host_,
                                nullptr, GetModuleHandleW(nullptr), nullptr);
        if (edit_ == nullptr)
        {
            GTEST_SKIP() << "RichEdit control could not be created";
        }

        // A predictable monospaced-ish font keeps coordinate math stable.
        font_ = CreateFontW(20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_TT_PRECIS,
                            CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"MS Gothic");
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }

    void TearDown() override
    {
        if (font_ != nullptr)
        {
            DeleteObject(font_);
        }
        if (host_ != nullptr)
        {
            DestroyWindow(host_); // destroys the child too
        }
        if (module_ != nullptr)
        {
            FreeLibrary(module_);
        }
    }

    void setText(const std::wstring &text)
    {
        SetWindowTextW(edit_, text.c_str());
    }

    /// Exactly what the popup's window procedure does: POINTL*, not MAKELPARAM.
    int charIndexAt(int x, int y) const
    {
        POINTL point = {x, y};
        return static_cast<int>(SendMessageW(edit_, EM_CHARFROMPOS, 0, reinterpret_cast<LPARAM>(&point)));
    }

    /// Client-area point at the horizontal centre of character @p index.
    POINT pointForChar(int index) const
    {
        const LRESULT packed = SendMessageW(edit_, EM_POSFROMCHAR, static_cast<WPARAM>(index), 0);
        POINT point{static_cast<LONG>(static_cast<short>(LOWORD(packed))),
                    static_cast<LONG>(static_cast<short>(HIWORD(packed)))};
        point.x += 4; // nudge inside the glyph box
        point.y += 4;
        return point;
    }

    HMODULE module_ = nullptr;
    HWND host_ = nullptr;
    HWND edit_ = nullptr;
    HFONT font_ = nullptr;
};

TEST_F(RichEditFixture, CharFromPosRoundTripsThroughPosFromChar)
{
    const std::wstring display = L"向い て い ます";
    setText(display);

    // Every character must map back to itself when we ask for its own
    // position — this is the contract the popup relies on.
    for (int index = 0; index < static_cast<int>(display.size()); ++index)
    {
        const POINT point = pointForChar(index);
        const int resolved = charIndexAt(point.x, point.y);
        EXPECT_EQ(resolved, index) << "char " << index << " did not round-trip";
    }
}

TEST_F(RichEditFixture, APointAnywhereInAGlyphIsThatGlyph)
{
    // EM_CHARFROMPOS gives the nearest caret, so the right part of glyph i
    // reads as i + 1 - the next word's first glyph when tokens touch.
    // glyphIndexFromCaret, as the popup applies it, turns that back.
    setText(L"\u3042\u3044\u3046\u3048"); // あいうえ
    for (int index = 0; index < 3; ++index)
    {
        const auto x = [this](int i)
        {
            const LRESULT packed = SendMessageW(edit_, EM_POSFROMCHAR, static_cast<WPARAM>(i), 0);
            return static_cast<int>(static_cast<short>(LOWORD(packed)));
        };
        const int left = x(index);
        const int right = x(index + 1);
        const POINT inside = pointForChar(index);
        for (const int x : {left + (right - left) / 5, left + (right - left) * 4 / 5})
        {
            const int caret = charIndexAt(x, inside.y);
            EXPECT_EQ(PopupText::glyphIndexFromCaret(caret, x, ::x_(edit_, caret)), index)
                << "x " << x << " in glyph " << index << " (" << left << ".." << right << "), caret " << caret;
        }
    }
}

TEST_F(RichEditFixture, ClickOnFirstTokenResolvesTheChain)
{
    // End-to-end for the real defect: a pixel inside 向い must produce a
    // decision that scans 向いています.
    const std::wstring display = L"向い て い ます";
    setText(display);

    const POINT point = pointForChar(0);
    const int index = charIndexAt(point.x, point.y);
    ASSERT_GE(index, 0);

    const auto decision = PopupInteraction::onClick(display, index, {});
    EXPECT_EQ(decision.action, PopupInteraction::Action::ScanFrom);
    EXPECT_EQ(decision.payload, "向いています");
    EXPECT_EQ(decision.fallback, "向い");
}

TEST_F(RichEditFixture, ClickInsideUnderlinedConstructionResolvesThePattern)
{
    const std::wstring display = L"向い て い ます";
    setText(display);

    // Mirror what createOcrPopup does: locate the construction surface in the
    // display text, then treat a pixel inside it as a click on the pattern.
    const auto span = PopupText::findSpan(display, L"ています");
    ASSERT_GE(span.first, 0);

    const std::vector<PopupInteraction::Span> spans{{span.first, span.second, "ています"}};

    const POINT point = pointForChar(span.first);
    const int index = charIndexAt(point.x, point.y);
    ASSERT_GE(index, 0);

    const auto decision = PopupInteraction::onClick(display, index, spans);
    EXPECT_EQ(decision.action, PopupInteraction::Action::LookupExact);
    EXPECT_EQ(decision.payload, "ています");
}

TEST_F(RichEditFixture, VerticalLayoutKeepsPerCharacterTokens)
{
    // Vertical popups put one codepoint per line; each is then its own token.
    const std::string vertical = PopupText::verticalize("東京都");
    const std::wstring display = PopupText::utf8ToWide(vertical);
    setText(display);

    const POINT point = pointForChar(2); // the 京 line
    const int index = charIndexAt(point.x, point.y);
    ASSERT_GE(index, 0);

    const auto bounds = PopupText::tokenBoundsAt(display, index);
    ASSERT_GE(bounds.first, 0);
    EXPECT_EQ(bounds.second - bounds.first, 1) << "vertical line should be one token";
}

TEST_F(RichEditFixture, TextRoundTripsThroughTheControl)
{
    // GetWindowText is how the popup reads back what it displayed; UTF-16
    // content must survive unchanged.
    const std::wstring display = PopupText::utf8ToWide("猫は「外来種」にならない");
    setText(display);

    const int length = GetWindowTextLengthW(edit_);
    ASSERT_EQ(length, static_cast<int>(display.size()));

    std::wstring readBack(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit_, readBack.data(), length + 1);
    readBack.resize(static_cast<size_t>(length));
    EXPECT_EQ(readBack, display);
}
} // anonymous namespace
