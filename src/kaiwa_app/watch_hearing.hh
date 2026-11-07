#pragma once
/**
 * @file watch_hearing.hh
 * @brief Hearing for Hear (specs 065 and 066): the sound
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
#include <memory>
#include <string>
#include <vector>

#include "kaiwa_asr/recognizer.hh"

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/hearing.hh"

namespace KaiwaUI::WatchHearing
{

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
    std::string modelDir; ///< a folder with model.json
    int threads = 1;
    float vadMinSilence = 0.0f; ///< 0: as the model says
    float vadThreshold = 0.0f;
    float partialInterval = 0.0f; ///< seconds between unfinished lines; 0: none
    std::string provider = "cpu"; ///< where the model runs: cpu, or directml
    /// Where the sound comes from: starts it, feeding @p sink, and says what
    /// application it is. Null: the real hearing service on @p region.
    std::function<bool(Kaiwa::Platform::Hearing::Sink sink, std::string &application, std::string &failureKey)>
        startSound;
    std::function<void()> stopSound;
    /// Loads the speech model (seconds); null: the real one, realRecognizer().
    /// Fills @p error and returns null when it cannot.
    std::function<std::unique_ptr<KaiwaAsr::Recognizer>(const Options &options, std::string &error)> makeRecognizer;
};

/// The real recognizer, ReazonSpeech or whichever model the options name, on
/// sherpa-onnx, in this process (spec 066). A build without KAIWA_HAS_ASR has
/// none and says so.
[[nodiscard]] std::unique_ptr<KaiwaAsr::Recognizer> realRecognizer(const Options &options, std::string &error);

/// Whether this application's ONNX Runtime has DirectML (a Windows build with
/// KAIWA_WITH_DIRECTML), so the speech model can run on the GPU.
[[nodiscard]] bool runtimeHasDirectML();

/// Where Hear's model runs, from asr.execution_provider: "directml" or
/// "cpu". On the GPU it is the model's GPU form, "<asr.model>-gpu" (its
/// encoder in full precision: the int8 one is slower on DirectML than on the
/// CPU). auto takes the GPU when the runtime has DirectML and the GPU form is
/// pinned, unless only the CPU form is downloaded: a learner who has it is
/// not asked for 600 MB more. gpu asks for the GPU form; cpu never uses it.
[[nodiscard]] std::string executionProvider();

/// The speech model Hear listens with (asr.model; ReazonSpeech k2 v2 unless
/// changed, in its GPU form on the GPU): its name, the folder it is kept in,
/// the file that pins it (the installer ships one, the download keeps one),
/// the folder a download goes to, and whether it is all there. Hear asks to
/// download it on first use.
[[nodiscard]] std::string modelName();
[[nodiscard]] std::string modelDir();
[[nodiscard]] std::string modelPins();
[[nodiscard]] std::string modelsRoot();
[[nodiscard]] bool modelReady();

/// Start the speech helper while the learner is still choosing the area, so
/// that its model (several seconds to load) is ready when the area is chosen.
/// It waits for begin(), which takes it over; end() stops it if the choice is
/// abandoned. Does nothing when the model is not downloaded.
void prepare();

/// Start hearing for Hear (spec 066) over @p region, with the settings as they
/// are now (asr.*, hear.*). Returns at once.
void begin(const Kaiwa::Platform::Rect &region);

/// Start again over the same region with the settings as they are now: the
/// voice detector's were changed.
void restart();

/// The same with everything given: for tests and tools.
void beginWith(Options options);

/// For tests and tools: prepare() with everything given (no sound yet), and
/// the hand-over that begin() does: false when nothing was prepared with these
/// launch settings (helper, model, threads, detector, update interval).
void prepareWith(Options options);
bool armWith(const Options &options);

/// Stop hearing. Returns at once; the session ends on its own thread.
void end();

/// Wait for the session to finish: the application is closing.
void shutdown();

/// A line the helper wrote: unfinished while the speaker is still talking,
/// then final.
using Heard = KaiwaAsr::Line; // preserve the audio and wall-clock stages through UI delivery

/// Heard lines since the last call, oldest first. UI thread.
[[nodiscard]] std::vector<Heard> takeLines();

[[nodiscard]] Status status();

} // namespace KaiwaUI::WatchHearing
