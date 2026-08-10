#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>
#include <algorithm>
#include <future>
#include <mutex>
#include <string>
#include <vector>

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
    /// Every dictionary present, nothing skipped (#318). Distinct from
    /// `success`, which only means nothing failed.
    bool complete = false;
    std::vector<std::string> skipped;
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

void markUpdateFinished(const DictManagement::UpdateSummary &summary)
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.running = false;
    s.hasResult = true;
    s.success = summary.ok;
    s.complete = summary.everythingInstalled();
    s.skipped = summary.disabled;
    s.skipped.insert(s.skipped.end(), summary.failed.begin(), summary.failed.end());
    if (summary.ok)
    {
        s.progress = 100;
        // "Nothing failed" is not "everything is here" (#318): a dictionary
        // disabled in settings is skipped and still reports success.
        s.message =
            s.complete ? "Dictionaries updated successfully." : "Update finished, but some dictionaries were skipped.";
    }
    else
    {
        s.message = "Dictionary update failed.";
    }
}

std::string joinNames(const std::vector<std::string> &names)
{
    std::string joined;
    for (const auto &name : names)
    {
        joined += joined.empty() ? name : ", " + name;
    }
    return joined;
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
                                 const auto summary = DictManagement::updateDatabasesDetailed(
                                     [](int pct, const char *msg) { updateProgressFromCallback(pct, msg); });
                                 markUpdateFinished(summary);
                                 return summary.ok;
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
                                .complete = s.complete,
                                .skipped = s.skipped,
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
        // Three outcomes, not two (#318). A run that skipped dictionaries did
        // not fail, but calling it "complete" is how the first-run screen came
        // to announce a corpus that was mostly absent.
        const ImVec4 green(0.2f, 0.6f, 0.2f, 1.0f);
        const ImVec4 amber(0.75f, 0.6f, 0.15f, 1.0f);
        const ImVec4 red(0.8f, 0.25f, 0.25f, 1.0f);
        if (!view.success)
        {
            ImGui::TextColored(red, "Update failed.");
        }
        else if (view.complete)
        {
            ImGui::TextColored(green, "Update complete.");
        }
        else
        {
            ImGui::TextColored(amber, "Update finished with dictionaries skipped.");
            if (!view.skipped.empty())
            {
                ImGui::TextDisabled("Skipped: %s", joinNames(view.skipped).c_str());
            }
        }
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
