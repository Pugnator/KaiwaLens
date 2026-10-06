/// @file session_report.cc
/// @brief `--log-session`'s report (spec 026 T029,
/// contracts/command-channel.md): the profile, the monitors GLFW sees, and
/// every service's choice. Built into the OS half on both systems: it asks
/// GLFW, which the portable half does not link.

#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/speech.hh"

#include <cstdint>
#include <GLFW/glfw3.h>

#include <cstdio>

namespace Kaiwa::Platform
{

std::vector<std::string> report()
{
    SessionProfile profile = session();
    int32_t count = 0;
    GLFWmonitor **monitors = glfwGetMonitors(&count);
    for (int32_t i = 0; i < count; ++i)
    {
        MonitorInfo m;
        const char *name = glfwGetMonitorName(monitors[i]);
        m.name = name != nullptr ? name : "?";
        glfwGetMonitorPos(monitors[i], &m.x, &m.y);
        if (const GLFWvidmode *mode = glfwGetVideoMode(monitors[i]))
        {
            m.width = mode->width;
            m.height = mode->height;
        }
        glfwGetMonitorWorkarea(monitors[i], &m.workX, &m.workY, &m.workWidth, &m.workHeight);
        float sy = 1.0f;
        glfwGetMonitorContentScale(monitors[i], &m.scale, &sy);
        profile.monitors.push_back(m);
    }
    for (const auto &voice : Speech::voices())
    {
        profile.japaneseVoices += voice.culture.rfind("ja", 0) == 0 ? 1 : 0;
    }
    std::vector<std::string> lines = describe(profile);
    if (count == 0)
    {
        lines.push_back("monitors: none (GLFW sees no display)");
    }
    for (const auto &choice : services())
    {
        lines.push_back(describe(choice));
    }
    return lines;
}

void printReport(const Options &options)
{
    // Printed even when init() says the application cannot run here: that
    // is exactly the report someone needs.
    const bool ready = static_cast<bool>(init(options));
    const bool glfw = glfwInit() == GLFW_TRUE;
    (void)std::fprintf(stderr, "%s session report%s\n", options.appId.c_str(), ready ? "" : " (it cannot run here)");
    for (const auto &line : report())
    {
        (void)std::fprintf(stderr, "  %s\n", line.c_str());
    }
    // Where this copy keeps its files (spec 027 T009): named, not created.
    Locations::init(options.appId);
    for (const auto &line : Locations::describe())
    {
        (void)std::fprintf(stderr, "  %s\n", line.c_str());
    }
    if (glfw)
    {
        glfwTerminate();
    }
    shutdown();
}

} // namespace Kaiwa::Platform
