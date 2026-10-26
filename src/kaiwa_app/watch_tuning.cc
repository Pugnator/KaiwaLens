#include "watch_tuning.hh"
#include "kaiwa_app.hh"
#include "host_window.hh"
#include "ui_text.hh"
#include "ui_tasks.hh"
#include "capture_toast.hh"
#include "kaiwa/platform/display.hh"
#include "kaiwa/platform/locations.hh"
#include "kaiwa/platform/overlay.hh"
#include "metrics/profiler.hh"
#include <chrono>
#include <algorithm>
#include <GLFW/glfw3.h>

namespace KaiwaUI::WatchTuning
{
namespace
{
HostWindow host({"KaiwaLens", false, false});
bool opened = false;
bool suspended = false;
} // namespace
void toggle()
{
    RECORD_CALL();
    if (opened)
    {
        close();
        return;
    }
    if (!host.create())
    {
        return;
    }
    opened = true;
    requestWatchTuningDismissHotkey(true);
    const auto pointer = Kaiwa::Platform::Display::pointer();
    const auto monitor = Kaiwa::Platform::Display::monitorAtPointer();
    Kaiwa::Platform::Rect bounds{0, 0, 640, 740};
    if (monitor)
    {
        glfwGetMonitorWorkarea(monitor, &bounds.x, &bounds.y, &bounds.width, &bounds.height);
    }
    const int width = std::min(480, bounds.width);
    const int height = std::min(740, bounds.height);
    const int x = pointer ? std::clamp(pointer->first, bounds.x, bounds.x + bounds.width - width) : bounds.x;
    const int y = pointer ? std::clamp(pointer->second, bounds.y, bounds.y + bounds.height - height) : bounds.y;
    host.place(x, y, width, height);
    // Keep the tuning window visible to Snipping Tool, OBS and ordinary
    // screenshots. Watch's own OCR protection is handled in its capture path.
    Kaiwa::Platform::Overlay::excludeFromCapture(host.window(), false);
    host.show();
}
void frame()
{
    RECORD_CALL();
    if (!opened || suspended)
    {
        return;
    }
    host.frame(
        []
        {
            ImGui::SetNextWindowPos(ImVec2(0, 0));
            ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
            const auto flags = ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoSavedSettings |
                               ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoNavFocus;
            bool keep = true;
            const bool watch = kaiwaWatchOn.load(std::memory_order_relaxed);
            const bool hear = kaiwaHearSession.load(std::memory_order_relaxed);
            if (ImGui::Begin(Text::label(watch && hear ? Text::key("settings.tab.watch_hear")
                                                       : hear ? Text::key("hear.tuning")
                                                              : Text::key("settings.strip.tuning")),
                             &keep, flags))
            {
                host.dragTitleBar();
                if (watch && hear && ImGui::BeginTabBar("##watch_hear_tuning_tabs"))
                {
                    if (ImGui::BeginTabItem(Text::label(Text::key("settings.tab.watch"))))
                    {
                        drawWatchReadingControls();
                        ImGui::EndTabItem();
                    }
                    if (ImGui::BeginTabItem(Text::label(Text::key("settings.tab.hear"))))
                    {
                        drawHearControls();
                        ImGui::EndTabItem();
                    }
                    ImGui::EndTabBar();
                }
                else if (hear)
                {
                    drawHearControls();
                }
                else
                {
                    drawWatchReadingControls();
                }
                if (Kaiwa::Metrics::enabled() && ImGui::Button(Text::label("settings.strip.profile.save")))
                {
                    const auto ticks = std::chrono::system_clock::now().time_since_epoch().count();
                    const auto file = Kaiwa::Platform::Locations::get(Kaiwa::Platform::LocationRole::State) /
                                      ("watch-profile-" + std::to_string(ticks));
                    const auto bytes = file.u8string();
                    const std::string path(bytes.begin(), bytes.end());
                    Tasks::run(
                        [path]
                        {
                            const bool saved = Kaiwa::Metrics::dump(path);
                            Tasks::post(
                                [saved, path]
                                {
                                    CaptureToast::show(
                                        saved ? Text::fill("settings.strip.profile.saved", {{"path", path}})
                                              : Text::tr("settings.strip.profile.failed"),
                                        !saved, 24, 24);
                                });
                        });
                }
            }
            ImGui::End();
            if (!keep)
            {
                close();
            }
        },
        ImVec4(0, 0, 0, 0));
}
void close()
{
    RECORD_CALL();
    opened = false;
    requestWatchTuningDismissHotkey(false);
    host.hide();
}
bool visible()
{
    return opened;
}
bool foreground()
{
    return Kaiwa::Platform::Overlay::isForeground(host.window());
}
void suspendCapture(bool pending)
{
    RECORD_CALL();
    suspended = pending && host.window() && !Kaiwa::Platform::Overlay::excludeFromCapture(host.window());
    if (suspended)
    {
        host.hide();
    }
    else if (opened && !host.visible())
    {
        host.show();
    }
}
void shutdown()
{
    RECORD_CALL();
    opened = false;
    requestWatchTuningDismissHotkey(false);
    host.destroy();
}
} // namespace KaiwaUI::WatchTuning
