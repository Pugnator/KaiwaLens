/// @file session_rules.cc
/// @brief The session profile's portable rules: the session type from the
/// environment, when KaiwaLens cannot run, and how the profile and the
/// service choices are logged (spec 026 FR-008).

#include "kaiwa/platform/session.hh"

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

SessionProfile profileFromEnvironment(const std::function<const char *(const char *)> &getenv)
{
    auto value = [&getenv](const char *name)
    {
        const char *v = getenv ? getenv(name) : nullptr;
        return v != nullptr ? std::string(v) : std::string();
    };
    SessionProfile p;
    p.system = System::Linux;
    p.session = sessionTypeFromEnvironment(getenv);
    p.desktop = value("XDG_CURRENT_DESKTOP");
    // XWayland sets DISPLAY for the session's clients; whether its server
    // answers is asked when GLFW connects (and its version by T071).
    p.xwayland = p.session == SessionType::Wayland && !value("DISPLAY").empty();
    // Until the bus is asked (T063), nothing says a tray is there.
    p.trayHost = false;
    return p;
}

namespace Refusal
{
const std::vector<std::string_view> &all()
{
    static const std::vector<std::string_view> codes{ScreenDenied,    ScreenRevoked,   NoShortcutService,
                                                     ShortcutRefused, ShortcutTaken,   NoTray,
                                                     NoSpeechService, NoJapaneseVoice, NoXWayland};
    return codes;
}

std::string withCode(std::string_view code, std::string_view detail)
{
    return detail.empty() ? std::string(code) : std::format("{}: {}", code, detail);
}

std::pair<std::string_view, std::string_view> splitReason(std::string_view reason)
{
    for (const std::string_view code : all())
    {
        if (!reason.starts_with(code))
        {
            continue;
        }
        const std::string_view rest = reason.substr(code.size());
        if (rest.empty())
        {
            return {code, {}};
        }
        if (rest.starts_with(": "))
        {
            return {code, rest.substr(2)};
        }
    }
    return {{}, reason};
}
} // namespace Refusal

std::string cannotRunReason(const SessionProfile &p, bool overlay)
{
    if (overlay && p.system == System::Linux && p.session == SessionType::Wayland && !p.xwayland)
    {
        return "this Wayland session has no XWayland (DISPLAY is not set). KaiwaLens places its windows over "
               "other applications through XWayland; turn it on in the desktop's settings or install the "
               "xwayland package, then log in again.";
    }
    return {};
}

std::string_view cannotRunCode(const SessionProfile &p, bool overlay)
{
    return cannotRunReason(p, overlay).empty() ? std::string_view() : Refusal::NoXWayland;
}

std::string describe(const ServiceChoice &c)
{
    const char *state = c.state == ServiceState::Ready               ? "ready"
                        : c.state == ServiceState::WaitingPermission ? "waiting-permission"
                        : c.state == ServiceState::Refused           ? "refused"
                                                                     : "unavailable";
    return std::format("{}: {} {}{}", c.service, c.implementation, state,
                       c.reason.empty() ? "" : " (" + c.reason + ")");
}

std::vector<std::string> describe(const SessionProfile &p)
{
    std::vector<std::string> lines;
    const char *session = p.session == SessionType::Windows ? "windows"
                          : p.session == SessionType::X11   ? "x11"
                          : p.session == SessionType::MacOS ? "macos"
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
                         : p.speech == SpeechEngine::AVSpeech         ? "avspeech"
                                                                      : "none";
    lines.push_back(std::format("speech={} japanese voices={}", speech, p.japaneseVoices));
    return lines;
}

} // namespace Kaiwa::Platform
