#pragma once
/**
 * @file watch_hearing.hh
 * @brief Hearing for Watch (spec 065, contracts/watch-hearing.md): the sound
 * of the application being watched goes to the speech helper (kaiwa_asr), and
 * what it writes comes back as lines for the reading strip.
 *
 * Everything that can wait - finding the application, starting the helper,
 * ScreenCaptureKit's start-up - is done on a thread of its own: begin() and
 * end() return at once, so Watch never stands still for sound. Hearing runs
 * only while Watch does, started by Watch's own hotkey (constitution,
 * Automation safety), and only when the learner switched it on.
 */

#include <functional>
#include <string>
#include <vector>

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/hearing.hh"

namespace KaiwaUI::WatchHearing
{

/// What the strip shows (asr.strip_source).
enum class StripSource
{
    Screen, ///< what is read on the screen: hearing stays off
    Speech, ///< what is said
    Both,   ///< the newest of the two
};

[[nodiscard]] StripSource stripSource();

/// Where hearing is, as a phrase key for the learner (watch.hearing.*) and
/// the detail that goes in it.
struct Status
{
    std::string key;     ///< empty while hearing is off
    std::string detail;  ///< the application, the model or the system's words
    bool active = false; ///< the helper is ready and sound is going to it
    double droppedSeconds = 0.0;
};

/// What a session needs from outside; the application's settings and the
/// real hearing service fill it in, a test supplies a fake helper and sound.
struct Options
{
    std::string helper;   ///< path of kaiwa_asr
    std::string modelDir; ///< a folder with model.json
    int threads = 2;
    /// Where the sound comes from: starts it, feeding @p sink, and says what
    /// application it is. Null: the real hearing service on @p region.
    std::function<bool(Kaiwa::Platform::Hearing::Sink sink, std::string &application, std::string &failureKey)>
        startSound;
    std::function<void()> stopSound;
};

/// Start hearing for a Watch over @p region, when asr.enabled and
/// asr.strip_source ask for it. Returns at once.
void begin(const Kaiwa::Platform::Rect &region);

/// The same with everything given: for tests and tools.
void beginWith(Options options);

/// Stop hearing. Returns at once; the session ends on its own thread.
void end();

/// Wait for the session to finish: the application is closing.
void shutdown();

/// Final heard lines since the last call, oldest first. UI thread.
[[nodiscard]] std::vector<std::string> takeLines();

[[nodiscard]] Status status();

} // namespace KaiwaUI::WatchHearing
