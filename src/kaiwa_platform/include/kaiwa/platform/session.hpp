/// @file session.hpp
/// @brief What the running system offers, detected once at start-up and
/// logged in full (spec 026 FR-008, data-model.md "SessionProfile").
#pragma once

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace Kaiwa::Platform
{

enum class System
{
    Windows,
    Linux
};

enum class SessionType
{
    Windows,
    X11,
    Wayland
};

enum class SpeechEngine
{
    None,
    Sapi,
    SpeechDispatcher
};

struct MonitorInfo
{
    std::string name;
    int x = 0, y = 0, width = 0, height = 0; ///< desktop coordinates
    int workX = 0, workY = 0, workWidth = 0, workHeight = 0;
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
    std::map<std::string, int> portals;
    bool appRegistered = false; ///< the desktop knows the app ID (FR-019)
    bool trayHost = true;       ///< a tray to put an icon in
    std::vector<MonitorInfo> monitors;
    SpeechEngine speech = SpeechEngine::None;
    int japaneseVoices = 0;
};

/// The session type from the environment alone, by the rule in
/// data-model.md: XDG_SESSION_TYPE, else WAYLAND_DISPLAY, else DISPLAY.
/// @p getenv is injected so the rule is testable.
SessionType sessionTypeFromEnvironment(const std::function<const char *(const char *)> &getenv);

/// One line per fact, for the start-up log and `--log-session`.
std::vector<std::string> describe(const SessionProfile &profile);

} // namespace Kaiwa::Platform
