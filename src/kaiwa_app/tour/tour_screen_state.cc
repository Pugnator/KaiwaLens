/**
 * @file tour_screen_state.cc
 * @brief What the pretend screen shows (spec 031 T008). See the header.
 */

#include "tour_screen_state.hh"
#include <cstdint>

namespace Tour
{

namespace
{
/// How long Hear it shows itself speaking, as the real card's button does.
constexpr float kSpeakingSeconds = 1.5f; // [H]

std::string_view after(std::string_view text, std::string_view prefix)
{
    return text.starts_with(prefix) ? text.substr(prefix.size()) : std::string_view();
}
} // namespace

PretendScreen PretendScreen::fromScene(std::string_view scene, bool learnerDark)
{
    PretendScreen screen;
    screen.pretendDark = learnerDark;
    if (scene.starts_with("video"))
    {
        screen.scene = Scene::Video;
        screen.watchArmed = scene == "video.armed";
        screen.stripFollowing = scene == "video.following";
        return screen;
    }
    if (scene.starts_with("desktop"))
    {
        screen.scene = Scene::Desktop;
        screen.trayMenuOpen = scene == "desktop.menu";
        screen.searchOpen = scene == "desktop.search";
        screen.settingsOpen = scene == "desktop.settings";
        return screen;
    }
    screen.scene = Scene::Page;
    if (scene == "page.armed")
    {
        screen.captureArmed = true;
    }
    if (scene == "page.popups")
    {
        screen.popupsShown = true;
    }
    if (std::string_view word = after(scene, "page.card:"); !word.empty())
    {
        // page.card:<word>, or page.card:<word>.kanji / .examples for a
        // chapter step that starts on that page.
        const std::size_t dot = word.find('.');
        if (dot != std::string_view::npos)
        {
            const std::string_view page = word.substr(dot + 1);
            screen.cardPage = page == "kanji"      ? CardPage::Kanji
                              : page == "examples" ? CardPage::Examples
                                                   : CardPage::Word;
            word = word.substr(0, dot);
        }
        screen.popupsShown = true;
        screen.cardWord = std::string(word);
    }
    return screen;
}

void PretendScreen::apply(Event event, std::string_view detail, const MockSet &set, float now)
{
    switch (event)
    {
    case Event::ShortcutPressed:
        if (detail == "watch")
        {
            watchArmed = true;
            nothingRecognised = false;
        }
        else
        {
            // A new capture clears the last one's result, as the real one does.
            captureArmed = true;
            popupsShown = false;
            nothingRecognised = false;
            cardWord.reset();
        }
        break;
    case Event::BoxOverText:
        captureArmed = false;
        popupsShown = true;
        nothingRecognised = false;
        break;
    case Event::BoxMissedText:
        captureArmed = false;
        watchArmed = false;
        popupsShown = false;
        nothingRecognised = true;
        break;
    case Event::WordPointed:
    case Event::CardOpened:
        if (set.word(detail) != nullptr)
        {
            cardWord = std::string(detail);
            cardPage = CardPage::Word;
            pitchShown = false;
            strokesEnlarged = false;
        }
        break;
    case Event::PitchPointed:
        pitchShown = cardWord.has_value();
        break;
    case Event::KanjiPageOpened:
        if (cardWord)
        {
            cardPage = CardPage::Kanji;
        }
        break;
    case Event::StrokesPointed:
        strokesEnlarged = cardWord.has_value() && cardPage == CardPage::Kanji;
        break;
    case Event::ExamplesOpened:
        if (cardWord)
        {
            cardPage = CardPage::Examples;
        }
        break;
    case Event::HearItClicked:
        if (cardWord)
        {
            speakingUntil = now + kSpeakingSeconds;
        }
        break;
    case Event::SubtitleBoxDrawn:
        if (watchArmed)
        {
            watchArmed = false;
            stripFollowing = true;
            followed = 0;
        }
        break;
    case Event::SubtitleAdvanced:
        if (!set.subtitles.empty())
        {
            subtitle = (subtitle + 1) % static_cast<int32_t>(set.subtitles.size());
        }
        if (stripFollowing)
        {
            ++followed;
        }
        break;
    case Event::TrayIconClicked:
        trayMenuOpen = true;
        break;
    case Event::SearchTyped:
    {
        searchText = std::string(detail);
        const auto it = set.searches.find(searchText);
        searchResults = it == set.searches.end() ? std::vector<std::string>{} : it->second;
        break;
    }
    case Event::SettingsOpened:
        settingsOpen = true;
        trayMenuOpen = false;
        break;
    case Event::SettingsThemeSwitched:
        pretendDark = !pretendDark;
        break;
    }
}

} // namespace Tour
