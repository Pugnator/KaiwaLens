/**
 * @file tst_tour_keys.cc
 * @brief The learner's binding as the chord the tour window watches for
 *        (spec 031 T010).
 */

#include <gtest/gtest.h>

#include "tour/tour_keys.hh"

using Tour::chordOf;

TEST(TourKeys, AChordIsBuiltFromTheBinding)
{
    EXPECT_EQ(chordOf("Ctrl+Alt+X", false), ImGuiKey_X | ImGuiMod_Ctrl | ImGuiMod_Alt);
    EXPECT_EQ(chordOf("Shift+F5", false), ImGuiKey_F5 | ImGuiMod_Shift);
    EXPECT_EQ(chordOf("Ctrl+Shift+J", false), ImGuiKey_J | ImGuiMod_Ctrl | ImGuiMod_Shift);
    EXPECT_EQ(chordOf("Alt+1", false), ImGuiKey_1 | ImGuiMod_Alt);

    // On the Mac the binding's Ctrl is Control, which ImGui reports as
    // Super, and its Win is Command, which ImGui reports as Ctrl.
    EXPECT_EQ(chordOf("Ctrl+Alt+X", true), ImGuiKey_X | ImGuiMod_Super | ImGuiMod_Alt);
    EXPECT_EQ(chordOf("Win+Shift+J", true), ImGuiKey_J | ImGuiMod_Ctrl | ImGuiMod_Shift);

    EXPECT_EQ(chordOf("", false), 0) << "no binding, no chord";
    EXPECT_EQ(chordOf("Ctrl+Nonsense", false), 0);
}
