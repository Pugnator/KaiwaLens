/// @file refusals.cc
/// @brief Refusal codes to phrases, once per run (spec 032 US3).

#include "refusals.hh"

#include "kaiwa/platform/session.hh"
#include "metrics/profiler.hh"
#include "ui_text.hh"

#include <mutex>
#include <set>
#include <string>

namespace KaiwaUI::Refusals
{

namespace
{
namespace R = Kaiwa::Platform::Refusal;

std::mutex g_mutex;
std::set<std::string, std::less<>> g_shown;
} // namespace

const std::vector<Entry> &catalogue()
{
    // One row per code, in the order of contracts/refusal-codes.md. Where an
    // existing phrase already ends with what to do, it is its own doKey.
    static const std::vector<Entry> entries{
        {R::ScreenDenied, "", "capture.status.screen_refused", "capture.status.screen_refused", Surface::CaptureStatus},
        {R::ScreenRevoked, "refusal.screen_revoked.title", "refusal.screen_revoked.body", "refusal.screen_revoked.do",
         Surface::CaptureStatus},
        {R::NoShortcutService, "refusal.no_shortcut_service.title", "refusal.no_shortcut_service.body",
         "refusal.no_shortcut_service.do", Surface::TrayBalloon},
        {R::ShortcutRefused, "tray.hotkey_portal.title", "tray.hotkey_portal.body", "tray.hotkey_portal.body",
         Surface::TrayBalloon},
        {R::ShortcutTaken, "tray.hotkey_unavailable.title", "tray.hotkey_unavailable.body",
         "tray.hotkey_unavailable.do", Surface::TrayBalloon},
        {R::NoTray, "", "menu.no_tray", "menu.no_tray", Surface::MenuWindow},
        {R::NoSpeechService, "", "card.voice.missing", "card.voice.missing", Surface::VoicePopup},
        {R::NoJapaneseVoice, "", "card.voice.missing", "card.voice.missing", Surface::VoicePopup},
        {R::NoXWayland, "refusal.no_xwayland.title", "refusal.no_xwayland.body", "refusal.no_xwayland.do",
         Surface::StartupPrompt},
    };
    return entries;
}

const Entry *find(std::string_view code)
{
    RECORD_CALL();
    for (const Entry &e : catalogue())
    {
        if (e.code == code)
        {
            return &e;
        }
    }
    return nullptr;
}

Show show(std::string_view code)
{
    RECORD_CALL();
    if (find(code) == nullptr)
    {
        return Show::Unknown;
    }
    const std::scoped_lock lock(g_mutex);
    return g_shown.emplace(code).second ? Show::First : Show::AlreadyShown;
}

namespace
{
/// The entry's phrases with @p detail and @p command filled in.
Message phrasesOf(const Entry &e, std::string_view detail, std::string_view command)
{
    const Lang::Args args{{"reason", detail}, {"command", command}};
    Message m;
    m.title = e.title.empty() ? std::string() : std::string(Text::tr(e.title));
    m.body = Text::fill(e.body, args);
    if (e.doKey != e.body)
    {
        m.body += '\n';
        m.body += Text::fill(e.doKey, args);
    }
    return m;
}
} // namespace

std::optional<Message> messageFor(std::string_view service, std::string_view reason, std::string_view command)
{
    RECORD_CALL();
    auto [code, detail] = Kaiwa::Platform::Refusal::splitReason(reason);
    if (code.empty() && service == "Hotkeys")
    {
        code = Kaiwa::Platform::Refusal::ShortcutRefused;
    }
    const Entry *e = find(code);
    if (e == nullptr || e->surface != Surface::TrayBalloon || show(code) != Show::First)
    {
        return std::nullopt;
    }
    return phrasesOf(*e, detail, command);
}

std::optional<Message> startupMessage(std::string_view code)
{
    RECORD_CALL();
    const Entry *e = find(code);
    if (e == nullptr || e->surface != Surface::StartupPrompt)
    {
        return std::nullopt;
    }
    return phrasesOf(*e, {}, {});
}

void resetForTests()
{
    const std::scoped_lock lock(g_mutex);
    g_shown.clear();
}

} // namespace KaiwaUI::Refusals
