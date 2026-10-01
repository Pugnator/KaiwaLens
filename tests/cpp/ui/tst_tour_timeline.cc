/**
 * @file tst_tour_timeline.cc
 * @brief A step's demonstration as keyframes (spec 031 T006): where the
 *        pretend pointer is at each instant, and what has happened by then.
 */

#include <gtest/gtest.h>

#include "tour/tour_timeline.hh"

using namespace Tour;

namespace
{
constexpr CanvasPoint kHome{100.0f, 100.0f};
} // namespace

TEST(TourTimeline, ThePointerMovesBetweenKeyframes)
{
    const Timeline timeline({Keyframe::move({300.0f, 100.0f}, 2.0f, Easing::Linear),
                             Keyframe::move({300.0f, 500.0f}, 1.0f, Easing::Linear)},
                            kHome);
    EXPECT_EQ(timeline.at(-1.0f).pointer, kHome);
    EXPECT_EQ(timeline.at(0.0f).pointer, kHome);
    EXPECT_FLOAT_EQ(timeline.at(1.0f).pointer.x, 200.0f);
    EXPECT_EQ(timeline.at(2.0f).pointer, (CanvasPoint{300.0f, 100.0f}));
    EXPECT_FLOAT_EQ(timeline.at(2.5f).pointer.y, 300.0f);
    EXPECT_EQ(timeline.at(9.0f).pointer, (CanvasPoint{300.0f, 500.0f}));
    EXPECT_TRUE(timeline.at(9.0f).finished);
    EXPECT_FALSE(timeline.at(2.5f).finished);

    // Eased, the pointer still starts and ends where it should, and is
    // half-way at half time.
    const Timeline eased({Keyframe::move({300.0f, 100.0f}, 2.0f)}, kHome);
    EXPECT_FLOAT_EQ(eased.at(1.0f).pointer.x, 200.0f);
    EXPECT_LT(eased.at(0.5f).pointer.x, 150.0f) << "slow at the start";
}

TEST(TourTimeline, ADragPressesMovesAndReleases)
{
    const Timeline timeline({Keyframe::drag({100.0f, 100.0f}, {500.0f, 300.0f}, 2.0f), Keyframe::wait(1.0f)}, kHome);
    EXPECT_TRUE(timeline.at(0.0f).pressed);
    EXPECT_TRUE(timeline.at(1.0f).pressed);
    EXPECT_FLOAT_EQ(timeline.at(1.0f).pointer.x, 300.0f);
    EXPECT_FALSE(timeline.at(2.5f).pressed) << "released at the end of the drag";
    EXPECT_EQ(timeline.at(2.5f).pointer, (CanvasPoint{500.0f, 300.0f}));

    const Timeline click({Keyframe::press(), Keyframe::wait(0.2f), Keyframe::release(), Keyframe::wait(0.2f)}, kHome);
    EXPECT_TRUE(click.at(0.1f).pressed);
    EXPECT_FALSE(click.at(0.3f).pressed);
}

TEST(TourTimeline, EventsAreReachedInOrderOnce)
{
    const Timeline timeline({Keyframe::wait(1.0f), Keyframe::emit("shortcut"), Keyframe::wait(1.0f),
                             Keyframe::emit("box"), Keyframe::emit("popups")},
                            kHome);
    EXPECT_TRUE(timeline.at(0.5f).events.empty());
    EXPECT_EQ(timeline.at(1.0f).events, (std::vector<std::string>{"shortcut"}));
    EXPECT_EQ(timeline.at(1.5f).events, (std::vector<std::string>{"shortcut"}));
    EXPECT_EQ(timeline.at(5.0f).events, (std::vector<std::string>{"shortcut", "box", "popups"}));
    EXPECT_TRUE(timeline.at(5.0f).finished);
}

TEST(TourTimeline, AChordIsShownForItsDuration)
{
    const Timeline timeline({Keyframe::wait(0.5f), Keyframe::chord("hotkeys.capture", 1.0f), Keyframe::wait(1.0f)},
                            kHome);
    EXPECT_TRUE(timeline.at(0.25f).chord.empty());
    EXPECT_EQ(timeline.at(0.5f).chord, "hotkeys.capture");
    EXPECT_EQ(timeline.at(1.4f).chord, "hotkeys.capture");
    EXPECT_TRUE(timeline.at(1.6f).chord.empty());
}

TEST(TourTimeline, TheLengthIsTheSumOfItsKeyframes)
{
    const Timeline timeline({Keyframe::move({1.0f, 1.0f}, 1.5f), Keyframe::press(), Keyframe::emit("x"),
                             Keyframe::drag({0.0f, 0.0f}, {1.0f, 1.0f}, 2.0f), Keyframe::chord("hotkeys.watch", 0.5f),
                             Keyframe::wait(-3.0f)},
                            kHome);
    EXPECT_FLOAT_EQ(timeline.length(), 4.0f) << "a negative duration counts as none";
    EXPECT_FLOAT_EQ(Timeline({}, kHome).length(), 0.0f);
    EXPECT_TRUE(Timeline({}, kHome).at(0.0f).finished);
}
