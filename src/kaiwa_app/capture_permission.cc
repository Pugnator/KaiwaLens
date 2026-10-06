/// @file capture_permission.cc
/// @brief Screen Recording, in the learner's words (spec 028 T033, FR-006).
///
/// macOS lets a program read the screen only with the Screen Recording
/// permission. The first time a capture is asked for without it, KaiwaLens
/// says why it needs it, then macOS asks. If it is still missing at a later
/// capture, KaiwaLens says where to turn it on. Nothing is shown at start,
/// and nothing on the other systems, where the answer is always yes.

#include "kaiwa_app.hh"
#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/prompt.hh"
#include "logger/log.hpp"
#include "metrics/profiler.hh"
#include "settings/manager.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"

bool ensureScreenPermission()
{
    RECORD_CALL();
    namespace Capture = Kaiwa::Platform::ScreenCapture;
    using Kaiwa::Platform::Prompt::Kind;
    // Set once KaiwaLens has explained and asked; cleared when the permission
    // is found granted, so a later refusal is explained again.
    constexpr const char *kExplained = "capture.screen_recording_explained";
    auto &settings = Settings::SettingsManager::get();
    // A refusal is asked about again only now, on the learner's own action
    // (spec 032 T021): never by a Watch tick.
    if (Capture::state() == Kaiwa::Platform::ServiceState::Refused)
    {
        Capture::askPermission();
    }
    if (Capture::permitted())
    {
        if (settings.getBool(kExplained, false))
        {
            settings.setBool(kExplained, false);
            KaiwaUI::Tasks::saveSettings();
        }
        return true;
    }
    if (!settings.getBool(kExplained, false))
    {
        // Our own words first, then macOS's prompt. The box blocks until it
        // is read, so the two never overlap.
        LOG_INFO("Capture: Screen Recording is not allowed; explaining, then asking macOS\n");
        Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("capture.permission.title"),
                                      KaiwaUI::Text::tr("capture.permission.explain"), Kind::Information);
        settings.setBool(kExplained, true);
        // In the background: the box above is the platform's own and stays
        // on this thread (macOS shows it only there); the file is not.
        KaiwaUI::Tasks::saveSettings();
        Capture::askPermission();
        return false;
    }
    LOG_INFO("Capture: Screen Recording is still not allowed\n");
    Kaiwa::Platform::Prompt::tell(KaiwaUI::Text::tr("capture.permission.title"),
                                  KaiwaUI::Text::tr("capture.permission.missing"), Kind::Warning);
    return false;
}
