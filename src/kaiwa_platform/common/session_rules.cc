/// @file session_rules.cc
/// @brief The session profile's portable rules: the session type from the
/// environment, and how the profile is logged (spec 026 FR-008).

#include "kaiwa/platform/session.hpp"

#include <format>
#include <string_view>

namespace Kaiwa::Platform
{

SessionType sessionTypeFromEnvironment(const std::function<const char *(const char *)> &getenv)
{
    auto set = [&getenv](const char *name)
    {
        const char *value = getenv ? getenv(name) : nullptr;
        return value != nullptr && *value != '\0' ? std::string_view(value) : std::string_view();
    };
    // XDG_SESSION_TYPE is what the login manager says the session is; the
    // display variables are what a child process can see when it is unset
    // (a terminal started from somewhere unusual, a CI shell).
    const std::string_view type = set("XDG_SESSION_TYPE");
    if (type == "wayland")
    {
        return SessionType::Wayland;
    }
    if (type == "x11")
    {
        return SessionType::X11;
    }
    if (!set("WAYLAND_DISPLAY").empty())
    {
        return SessionType::Wayland;
    }
    return SessionType::X11;
}

std::vector<std::string> describe(const SessionProfile &p)
{
    std::vector<std::string> lines;
    const char *session = p.session == SessionType::Windows ? "windows"
                          : p.session == SessionType::X11   ? "x11"
                                                            : "wayland";
    lines.push_back(std::format("session={} desktop={} xwayland={}{}", session, p.desktop.empty() ? "-" : p.desktop,
                                p.xwayland ? "yes" : "no",
                                p.xwaylandVersion.empty() ? "" : " (" + p.xwaylandVersion + ")"));
    std::string portals;
    for (const auto &[name, version] : p.portals)
    {
        portals += std::format("{}{}=v{}", portals.empty() ? "" : " ", name, version);
    }
    lines.push_back("portals: " + (portals.empty() ? std::string("none") : portals));
    lines.push_back(
        std::format("app registered={} tray host={}", p.appRegistered ? "yes" : "no", p.trayHost ? "yes" : "no"));
    for (const auto &m : p.monitors)
    {
        lines.push_back(
            std::format("monitor {} {}x{} at {},{} scale {:.2f}", m.name, m.width, m.height, m.x, m.y, m.scale));
    }
    const char *speech = p.speech == SpeechEngine::Sapi               ? "sapi"
                         : p.speech == SpeechEngine::SpeechDispatcher ? "speech-dispatcher"
                                                                      : "none";
    lines.push_back(std::format("speech={} japanese voices={}", speech, p.japaneseVoices));
    return lines;
}

} // namespace Kaiwa::Platform
