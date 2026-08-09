#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <future>
#include <mutex>
#include <string>

#include "kaiwa_app.hpp"
#include "kaiwalens.hpp"

namespace
{
struct UpdateState
{
    std::mutex mutex;
    std::future<bool> worker;
    bool running = false;
    bool cancelRequested = false;
    bool hasResult = false;
    bool success = false;
    int progress = 0;
    std::string message = "Ready.";
};

UpdateState &state()
{
    static UpdateState global;
    return global;
}

void updateProgressFromCallback(int pct, const char *msg)
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.progress = (std::max)(0, (std::min)(pct, 100));
    if (msg != nullptr)
    {
        s.message = msg;
    }
}

void markUpdateFinished(bool ok)
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.running = false;
    s.hasResult = true;
    s.success = ok;
    if (ok)
    {
        s.progress = 100;
        s.message = "Dictionaries updated successfully.";
    }
    else
    {
        s.message = "Dictionary update failed.";
    }
}

void requestCancel()
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    if (!s.running)
    {
        return;
    }
    s.cancelRequested = true;
    DictManagement::cancelUpdate();
    s.message = "Cancelling update...";
}
} // namespace

bool startDictionaryUpdate()
{
    auto &s = state();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.running)
        {
            return false;
        }

        s.running = true;
        s.cancelRequested = false;
        s.hasResult = false;
        s.success = false;
        s.progress = 0;
        s.message = "Preparing dictionary update...";
    }

    auto worker = std::async(std::launch::async,
                             []()
                             {
                                 bool ok = DictManagement::updateDatabases([](int pct, const char *msg)
                                                                           { updateProgressFromCallback(pct, msg); });
                                 markUpdateFinished(ok);
                                 return ok;
                             });

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.worker = std::move(worker);
    }

    return true;
}

bool isDictionaryUpdateRunning()
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.running;
}

void requestDictionaryUpdateCancel()
{
    requestCancel();
}

DictionaryUpdateView getDictionaryUpdateView()
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return DictionaryUpdateView{.running = s.running,
                                .cancelRequested = s.cancelRequested,
                                .hasResult = s.hasResult,
                                .success = s.success,
                                .progress = s.progress,
                                .message = s.message};
}

bool drawDictionaryUpdateContent(bool showCloseButton)
{
    DictionaryUpdateView view = getDictionaryUpdateView();

    int clampedProgress = (std::max)(0, (std::min)(view.progress, 100));
    float progressValue = static_cast<float>(clampedProgress) / 100.0f;
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float progressWidth = avail.x > 0.0f ? avail.x : 320.0f;

    ImGui::TextUnformatted(view.running ? "Updating dictionaries" : "Dictionary update status");
    ImGui::Spacing();

    std::string progressLabel = std::to_string(clampedProgress) + "%";
    ImGui::ProgressBar(progressValue, ImVec2(progressWidth, 0.0f), progressLabel.c_str());

    ImGui::Spacing();
    if (!view.message.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + progressWidth);
        ImGui::TextWrapped("%s", view.message.c_str());
        ImGui::PopTextWrapPos();
    }

    if (view.hasResult && !view.running)
    {
        ImGui::Spacing();
        ImVec4 color = view.success ? ImVec4(0.2f, 0.6f, 0.2f, 1.0f) : ImVec4(0.8f, 0.25f, 0.25f, 1.0f);
        ImGui::TextColored(color, view.success ? "Update complete." : "Update failed.");
    }

    bool requestClose = false;
    if (showCloseButton)
    {
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        ImGui::BeginDisabled(!view.running);
        if (ImGui::Button(view.cancelRequested ? "Cancelling..." : "Cancel", ImVec2(120.0f, 0.0f)))
        {
            if (!view.cancelRequested)
            {
                requestDictionaryUpdateCancel();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(view.running);
        if (ImGui::Button("Close", ImVec2(120.0f, 0.0f)))
        {
            requestClose = true;
        }
        ImGui::EndDisabled();
        ImGui::SetWindowFontScale(1.0f);
    }

    return requestClose;
}
