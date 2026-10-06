/**
 * @file tour_screen_state.hh
 * @brief What the pretend screen shows, and how each event changes it
 *        (spec 031 T008, data-model.md). Pure: no window, no drawing.
 *
 * The demonstration and the learner drive the same state through the same
 * events: when the pretend pointer draws a box over the page, and when the
 * learner does, the popups appear by one path. The drawing half
 * (tour_screen.cc) reads this and draws; it decides nothing.
 */

#pragma once

#include "tour/tour_mock.hh"
#include "tour_model.hh"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Tour
{

enum class Scene
{
    /// A pretend document with the mock page: the reading and card chapters.
    Page,
    /// A pretend video player with the mock subtitles: Watch.
    Video,
    /// The pretend desktop's own furniture: notification area, search, Settings.
    Desktop,
};

enum class CardPage
{
    Word,
    Kanji,
    Examples,
};

struct PretendScreen
{
    Scene scene = Scene::Page;

    /// The capture shortcut was pressed: the pretend screen waits for a box.
    bool captureArmed = false;
    /// A box was drawn over the page's text; the popups are up.
    bool popupsShown = false;
    /// The last box missed the text: "nothing recognised" is shown.
    bool nothingRecognised = false;

    /// The word the card is open on, a mock word id.
    std::optional<std::string> cardWord;
    CardPage cardPage = CardPage::Word;
    bool pitchShown = false;
    bool strokesEnlarged = false;
    /// Hear it was pressed: the button shows it speaking until then
    /// (seconds on the tour's clock). No sound is made (FR-002).
    float speakingUntil = 0.0f;

    /// The Watch shortcut was pressed: the pretend screen waits for a box
    /// over the subtitle.
    bool watchArmed = false;
    /// The reading line follows the pretend video's subtitles.
    bool stripFollowing = false;
    /// Which subtitle the pretend video shows.
    int32_t subtitle = 0;
    /// How many subtitles the reading line has followed since it started:
    /// the follow step's detail (spec 031 T030).
    int32_t followed = 0;

    bool trayMenuOpen = false;
    bool searchOpen = false;
    bool settingsOpen = false;
    std::string searchText;
    /// Mock word ids found for searchText; empty for a query it does not know.
    std::vector<std::string> searchResults;
    /// The pretend Settings' theme switch: the pretend screen's own, never
    /// the learner's (US4 scenario 3).
    bool pretendDark = false;

    /// A step's starting screen, from its `scene` (`page`, `page.armed`,
    /// `page.card:nihon`, `page.card:nihon.kanji`, `page.popups`, `video`, `video.armed`, `video.following`, `desktop`,
    /// `desktop.menu`, `desktop.search`, `desktop.settings`). An unknown scene is the page.
    static PretendScreen fromScene(std::string_view scene, bool learnerDark);

    /// One event, from the demonstration or the learner. @p now is the
    /// tour's clock, for what lasts (Hear it).
    void apply(Event event, std::string_view detail, const MockSet &set, float now);

    bool speaking(float now) const
    {
        return now < speakingUntil;
    }
};

} // namespace Tour
