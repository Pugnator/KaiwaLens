/// @file session.hh
/// @brief What the running system offers, detected once at start-up and
/// logged in full (spec 026 FR-008, data-model.md "SessionProfile").
#pragma once

#include "kaiwa/platform/events.hh"

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace Kaiwa::Platform
{

enum class System
{
    Windows,
    Linux,
    MacOS ///< a developer build, not a release (spec 028)
};

enum class SessionType
{
    Windows,
    X11,
    Wayland,
    MacOS ///< AppKit's one session (spec 028 T009)
};

enum class SpeechEngine
{
    None,
    Sapi,
    SpeechDispatcher,
    AVSpeech ///< macOS's AVSpeechSynthesizer (spec 028 T009)
};

struct MonitorInfo
{
    std::string name;
    int32_t x = 0, y = 0, width = 0, height = 0; ///< desktop coordinates
    int32_t workX = 0, workY = 0, workWidth = 0, workHeight = 0;
    float scale = 1.0f; ///< physical per logical
};

struct SessionProfile
{
    System system = System::Windows;
    SessionType session = SessionType::Windows;
    std::string desktop;         ///< XDG_CURRENT_DESKTOP, "" on Windows
    bool xwayland = false;       ///< a Wayland session whose X server answered
    std::string xwaylandVersion; ///< "24.1.0"; "" when unknown or not Wayland
    /// Portal interfaces present and their versions: "ScreenCast" -> 5,
    /// "GlobalShortcuts" -> 1, "Registry" -> 1. Absent means not offered.
    std::map<std::string, int32_t> portals;
    bool packaged = false;      ///< Windows package identity (MSIX): updates belong to the package manager.
    bool appRegistered = false; ///< the desktop knows the app ID (FR-019)
    bool trayHost = true;       ///< a tray to put an icon in
    std::vector<MonitorInfo> monitors;
    SpeechEngine speech = SpeechEngine::None;
    int32_t japaneseVoices = 0;
};

/// One boundary function's implementation on this system, and how ready
/// it is (data-model.md "Service and ServiceChoice").
struct ServiceChoice
{
    std::string service;        ///< "Hotkeys", "ScreenCapture", ...
    std::string implementation; ///< "win32", "x11-grab", "none", ...
    ServiceState state = ServiceState::Unavailable;
    std::string reason; ///< for refused/unavailable: the OS reply or the missing piece
};

/// The session type from the environment alone, by the rule in
/// data-model.md: XDG_SESSION_TYPE, else WAYLAND_DISPLAY, else DISPLAY.
/// @p getenv is injected so the rule is testable.
SessionType sessionTypeFromEnvironment(const std::function<const char *(const char *)> &getenv);

/// What a Linux session's environment says, before anything is asked of
/// the display server or the bus: the session type, the desktop, and
/// XWayland where a Wayland session also sets DISPLAY. Those questions
/// (the X server's version, the portals, the tray host) fill in the rest.
SessionProfile profileFromEnvironment(const std::function<const char *(const char *)> &getenv);

/// Why an application needing windows over other applications (@p overlay)
/// cannot run in @p profile; "" when it can. A Wayland session without
/// XWayland is the one case (data-model.md "Rules"): KaiwaLens stops,
/// Kotoba Battle runs.
std::string cannotRunReason(const SessionProfile &profile, bool overlay);

/// The same case as a refusal code (Refusal::NoXWayland), "" when it can
/// run: the application says it in the learner's language (spec 032 T012);
/// cannotRunReason's English stays for the log.
std::string_view cannotRunCode(const SessionProfile &profile, bool overlay);

/// Why a service is refused or missing, as a stable code the application
/// turns into the learner's language (spec 032, contracts/refusal-codes.md).
/// The platform has no interface text: it reports "<code>: <detail>", the
/// detail in English for the log, and the application keys on the code.
namespace Refusal
{
inline constexpr std::string_view ScreenDenied = "screen-denied";
inline constexpr std::string_view ScreenRevoked = "screen-revoked";
inline constexpr std::string_view NoShortcutService = "no-shortcut-service";
inline constexpr std::string_view ShortcutRefused = "shortcut-refused";
inline constexpr std::string_view ShortcutTaken = "shortcut-taken";
inline constexpr std::string_view NoTray = "no-tray";
inline constexpr std::string_view NoSpeechService = "no-speech-service";
inline constexpr std::string_view NoJapaneseVoice = "no-japanese-voice";
inline constexpr std::string_view NoXWayland = "no-xwayland";

/// Every code, in the order of the contract's table.
const std::vector<std::string_view> &all();

/// "<code>: <detail>" for a ServiceStateChanged reason.
std::string withCode(std::string_view code, std::string_view detail);

/// {code, detail}. A reason that does not start with a known code followed
/// by ": " - or by nothing - comes back as {"", reason}, so English text that
/// happens to contain ": " is never misread as a code.
std::pair<std::string_view, std::string_view> splitReason(std::string_view reason);
} // namespace Refusal

/// One line per fact, for the start-up log and `--log-session`.
std::vector<std::string> describe(const SessionProfile &profile);

/// "Hotkeys: x11-grab ready", "Tray: none unavailable (no tray host)".
std::string describe(const ServiceChoice &choice);

} // namespace Kaiwa::Platform
