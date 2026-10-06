/**
 * @file tst_tour_screen.cc
 * @brief What the pretend screen shows after each event (spec 031 T008).
 *        The same events come from a demonstration and from the learner.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "tour/tour_screen_state.hh"

using namespace Tour;

namespace
{
const MockSet &mock()
{
    const MockSet *set = mockSet();
    if (set == nullptr)
    {
        static const MockSet empty;
        ADD_FAILURE() << "the embedded mock set does not load";
        return empty;
    }
    return *set;
}

/// The first word of the page, the one the reading chapter points at.
std::string firstPageWord()
{
    const MockSet &set = mock();
    return set.page.empty() || set.page.front().tokens.empty() ? std::string() : set.page.front().tokens.front().word;
}
} // namespace

TEST(TourScreen, ABoxOverTheTextShowsThePopups)
{
    PretendScreen screen = PretendScreen::fromScene("page", false);
    EXPECT_FALSE(screen.popupsShown);
    screen.apply(Event::ShortcutPressed, "capture", mock(), 0.0f);
    EXPECT_TRUE(screen.captureArmed);
    screen.apply(Event::BoxOverText, {}, mock(), 1.0f);
    EXPECT_FALSE(screen.captureArmed);
    EXPECT_TRUE(screen.popupsShown);
    EXPECT_FALSE(screen.nothingRecognised);
}

TEST(TourScreen, ABoxThatMissesShowsNothing)
{
    PretendScreen screen = PretendScreen::fromScene("page", false);
    screen.apply(Event::ShortcutPressed, "capture", mock(), 0.0f);
    screen.apply(Event::BoxMissedText, {}, mock(), 1.0f);
    EXPECT_FALSE(screen.popupsShown);
    EXPECT_TRUE(screen.nothingRecognised);
    // Trying again clears it.
    screen.apply(Event::ShortcutPressed, "capture", mock(), 2.0f);
    EXPECT_FALSE(screen.nothingRecognised);
    screen.apply(Event::BoxOverText, {}, mock(), 3.0f);
    EXPECT_TRUE(screen.popupsShown);
}

TEST(TourScreen, PointingAtAWordOpensItsCard)
{
    const std::string word = firstPageWord();
    ASSERT_FALSE(word.empty());
    PretendScreen screen = PretendScreen::fromScene("page.popups", false);
    EXPECT_TRUE(screen.popupsShown);
    screen.apply(Event::WordPointed, "no-such-word", mock(), 0.0f);
    EXPECT_FALSE(screen.cardWord.has_value()) << "a word the mock does not have opens nothing";
    screen.apply(Event::WordPointed, word, mock(), 0.0f);
    ASSERT_TRUE(screen.cardWord.has_value());
    EXPECT_EQ(*screen.cardWord, word);
    EXPECT_EQ(screen.cardPage, CardPage::Word);

    // The card's own parts.
    screen.apply(Event::StrokesPointed, {}, mock(), 0.0f);
    EXPECT_FALSE(screen.strokesEnlarged) << "the strokes are on the kanji page";
    screen.apply(Event::KanjiPageOpened, {}, mock(), 0.0f);
    screen.apply(Event::StrokesPointed, {}, mock(), 0.0f);
    EXPECT_TRUE(screen.strokesEnlarged);
    screen.apply(Event::HearItClicked, {}, mock(), 10.0f);
    EXPECT_TRUE(screen.speaking(11.0f));
    EXPECT_FALSE(screen.speaking(12.0f));

    const PretendScreen opened = PretendScreen::fromScene("page.card:" + word, false);
    ASSERT_TRUE(opened.cardWord.has_value());
    EXPECT_EQ(*opened.cardWord, word);
}

TEST(TourScreen, TheReadingLineFollowsTheSubtitle)
{
    PretendScreen screen = PretendScreen::fromScene("video", false);
    EXPECT_EQ(screen.scene, Scene::Video);
    screen.apply(Event::SubtitleBoxDrawn, {}, mock(), 0.0f);
    EXPECT_FALSE(screen.stripFollowing) << "a box before the Watch shortcut starts nothing";
    screen.apply(Event::ShortcutPressed, "watch", mock(), 0.0f);
    EXPECT_FALSE(screen.captureArmed) << "Watch's shortcut is not capture's";
    screen.apply(Event::SubtitleBoxDrawn, {}, mock(), 1.0f);
    EXPECT_TRUE(screen.stripFollowing);
    const int32_t count = static_cast<int32_t>(mock().subtitles.size());
    ASSERT_GE(count, 3);
    screen.apply(Event::SubtitleAdvanced, {}, mock(), 2.0f);
    screen.apply(Event::SubtitleAdvanced, {}, mock(), 3.0f);
    EXPECT_EQ(screen.subtitle, 2);
    for (int32_t i = 2; i < count; ++i)
    {
        screen.apply(Event::SubtitleAdvanced, {}, mock(), 4.0f);
    }
    EXPECT_EQ(screen.subtitle, 0) << "the pretend video starts over";
}

TEST(TourScreen, ThePretendThemeIsTheTours)
{
    PretendScreen screen = PretendScreen::fromScene("desktop.settings", true);
    EXPECT_TRUE(screen.settingsOpen);
    EXPECT_TRUE(screen.pretendDark) << "the pretend screen starts in the learner's theme";
    screen.apply(Event::SettingsThemeSwitched, {}, mock(), 0.0f);
    EXPECT_FALSE(screen.pretendDark);

    screen.apply(Event::SearchTyped, "nothing-like-this", mock(), 0.0f);
    EXPECT_TRUE(screen.searchResults.empty());
    ASSERT_FALSE(mock().searches.empty());
    const auto &[query, ids] = *mock().searches.begin();
    screen.apply(Event::SearchTyped, query, mock(), 0.0f);
    EXPECT_EQ(screen.searchResults, ids);
}
