/**
 * @file tst_session_rules.cc
 * @brief What a Linux session's environment says, and when KaiwaLens
 * cannot run there (spec 026 T027, data-model.md "SessionProfile").
 *
 * The environment is injected, so the rules are checked on either system.
 */

#include <gtest/gtest.h>

#include "kaiwa/platform/session.hh"

#include <map>
#include <memory>
#include <string>

using namespace Kaiwa::Platform;

namespace
{
std::function<const char *(const char *)> env(std::map<std::string, std::string> values)
{
    auto shared = std::make_shared<std::map<std::string, std::string>>(std::move(values));
    return [shared](const char *name) -> const char *
    {
        const auto found = shared->find(name);
        return found == shared->end() ? nullptr : found->second.c_str();
    };
}
} // namespace

TEST(SessionRules, TheLoginManagerSaysFirst)
{
    // XDG_SESSION_TYPE wins over the display variables: GNOME on Wayland
    // sets DISPLAY too, for XWayland.
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"XDG_SESSION_TYPE", "wayland"}, {"DISPLAY", ":0"}})),
              SessionType::Wayland);
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"XDG_SESSION_TYPE", "x11"}, {"WAYLAND_DISPLAY", "wayland-0"}})),
              SessionType::X11);
}

TEST(SessionRules, WithoutTheLoginManagerTheDisplayVariablesDecide)
{
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"WAYLAND_DISPLAY", "wayland-0"}, {"DISPLAY", ":0"}})),
              SessionType::Wayland);
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"DISPLAY", ":99"}})), SessionType::X11);
    // "tty" (a console login running startx) and an empty value fall through.
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"XDG_SESSION_TYPE", "tty"}, {"DISPLAY", ":0"}})), SessionType::X11);
    EXPECT_EQ(sessionTypeFromEnvironment(env({{"XDG_SESSION_TYPE", ""}, {"WAYLAND_DISPLAY", "wayland-1"}})),
              SessionType::Wayland);
}

TEST(SessionRules, TheProfileCarriesTheDesktopAndXWayland)
{
    const SessionProfile gnome = profileFromEnvironment(
        env({{"XDG_SESSION_TYPE", "wayland"}, {"XDG_CURRENT_DESKTOP", "ubuntu:GNOME"}, {"DISPLAY", ":0"}}));
    EXPECT_EQ(gnome.system, System::Linux);
    EXPECT_EQ(gnome.session, SessionType::Wayland);
    EXPECT_EQ(gnome.desktop, "ubuntu:GNOME");
    EXPECT_TRUE(gnome.xwayland);

    const SessionProfile xfce = profileFromEnvironment(env({{"XDG_SESSION_TYPE", "x11"}, {"DISPLAY", ":0"}}));
    EXPECT_EQ(xfce.session, SessionType::X11);
    // XWayland is a Wayland session's X server, not an X11 session's own.
    EXPECT_FALSE(xfce.xwayland);
    // Nothing has asked the bus for a tray host yet.
    EXPECT_FALSE(xfce.trayHost);
}

TEST(SessionRules, KaiwaLensStopsOnWaylandWithoutXWayland)
{
    const SessionProfile noX = profileFromEnvironment(env({{"XDG_SESSION_TYPE", "wayland"}}));
    ASSERT_FALSE(noX.xwayland);
    const std::string reason = cannotRunReason(noX, /*overlay=*/true);
    EXPECT_NE(reason.find("XWayland"), std::string::npos) << reason;
    // It names what to do, not only what is wrong (FR-007).
    EXPECT_NE(reason.find("xwayland package"), std::string::npos) << reason;

    // Kotoba Battle needs no window over other applications: it runs.
    EXPECT_EQ(cannotRunReason(noX, /*overlay=*/false), "");

    const SessionProfile withX = profileFromEnvironment(env({{"XDG_SESSION_TYPE", "wayland"}, {"DISPLAY", ":1"}}));
    EXPECT_EQ(cannotRunReason(withX, true), "");
    EXPECT_EQ(cannotRunReason(SessionProfile{}, true), ""); // Windows
}

TEST(SessionRules, EachServiceIsOneLine)
{
    EXPECT_EQ(describe(ServiceChoice{"Hotkeys", "x11-grab", ServiceState::Ready, {}}), "Hotkeys: x11-grab ready");
    EXPECT_EQ(describe(ServiceChoice{"Tray", "none", ServiceState::Unavailable, "no tray host"}),
              "Tray: none unavailable (no tray host)");
    EXPECT_EQ(describe(ServiceChoice{"ScreenCapture", "portal-screencast", ServiceState::WaitingPermission, {}}),
              "ScreenCapture: portal-screencast waiting-permission");
    EXPECT_EQ(describe(ServiceChoice{"ScreenCapture", "portal-screencast", ServiceState::Refused, "denied"}),
              "ScreenCapture: portal-screencast refused (denied)");
}

TEST(SessionRules, TheProfileIsLoggedInFull)
{
    SessionProfile p = profileFromEnvironment(
        env({{"XDG_SESSION_TYPE", "wayland"}, {"XDG_CURRENT_DESKTOP", "KDE"}, {"DISPLAY", ":0"}}));
    p.xwaylandVersion = "24.1.0";
    p.portals = {{"GlobalShortcuts", 1}, {"ScreenCast", 5}};
    const auto lines = describe(p);
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(lines[0], "session=wayland desktop=KDE xwayland=yes (24.1.0)");
    EXPECT_EQ(lines[1], "portals: GlobalShortcuts=v1 ScreenCast=v5");
    EXPECT_EQ(lines[2], "app registered=no tray host=no");
}

TEST(SessionRules, AMacProfileSaysSo)
{
    // Spec 028 T009: macos/platform_macos.mm fills this in; the report names
    // the Mac and its speech engine as it names the other systems'.
    SessionProfile p;
    p.system = System::MacOS;
    p.session = SessionType::MacOS;
    p.speech = SpeechEngine::AVSpeech;
    p.japaneseVoices = 2;
    const auto lines = describe(p);
    ASSERT_GE(lines.size(), 4u);
    EXPECT_EQ(lines[0], "session=macos desktop=- xwayland=no");
    EXPECT_EQ(lines.back(), "speech=avspeech japanese voices=2");
}

// Spec 032 T002: a refusal travels as "<code>: <detail>" (contracts/
// refusal-codes.md); the application keys on the code, never on the prose.
TEST(PlatformRefusal, SplitReasonReadsACodeAndItsDetail)
{
    const auto [code, detail] = Refusal::splitReason("screen-denied: the portal answered 1 (cancelled)");
    EXPECT_EQ(code, Refusal::ScreenDenied);
    EXPECT_EQ(detail, "the portal answered 1 (cancelled)");
}

TEST(PlatformRefusal, SplitReasonReadsABareCode)
{
    const auto [code, detail] = Refusal::splitReason("no-tray");
    EXPECT_EQ(code, Refusal::NoTray);
    EXPECT_EQ(detail, "");
}

TEST(PlatformRefusal, SplitReasonLeavesProseWithoutACodeAlone)
{
    // English that contains ": " is not a code.
    const auto [code, detail] = Refusal::splitReason("no tray on this desktop: no StatusNotifierWatcher");
    EXPECT_EQ(code, "");
    EXPECT_EQ(detail, "no tray on this desktop: no StatusNotifierWatcher");
    // A code's prefix followed by more letters is not that code.
    EXPECT_EQ(Refusal::splitReason("no-trayful").first, "");
}

TEST(PlatformRefusal, WithCodeRoundTrips)
{
    for (const std::string_view c : Refusal::all())
    {
        const std::string reason = Refusal::withCode(c, "detail: with a colon");
        const auto [code, detail] = Refusal::splitReason(reason);
        EXPECT_EQ(code, c);
        EXPECT_EQ(detail, "detail: with a colon");
    }
    EXPECT_EQ(Refusal::all().size(), 9u);
}

// Spec 032 T012: the one case KaiwaLens cannot run is a code the
// application says in the learner's language; the English is for the log.
TEST(SessionRules, NoXWaylandIsACode)
{
    SessionProfile noX;
    noX.system = System::Linux;
    noX.session = SessionType::Wayland;
    noX.xwayland = false;
    EXPECT_EQ(cannotRunCode(noX, /*overlay=*/true), Refusal::NoXWayland);
    EXPECT_FALSE(cannotRunReason(noX, true).empty()) << "the log keeps the English";
    EXPECT_EQ(cannotRunCode(noX, /*overlay=*/false), "") << "an application without overlays runs";
    SessionProfile withX = noX;
    withX.xwayland = true;
    EXPECT_EQ(cannotRunCode(withX, true), "");
}
