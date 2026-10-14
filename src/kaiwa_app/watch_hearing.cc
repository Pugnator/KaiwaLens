#include "watch_hearing.hh"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <memory>
#include <mutex>
#include <span>
#include <thread>

#include <nlohmann/json.hpp>

#include "kaiwa/platform/child.hh"
#include "kaiwa/platform/process.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"
#include "ui_text.hh"
#include "update/asr_model.hh"

namespace KaiwaUI::WatchHearing
{

namespace
{
using namespace std::chrono_literals;
namespace fs = std::filesystem;

constexpr int kRate = 16000;
// Sound waiting to go to the helper beyond this is dropped, oldest first: the
// helper does the same for what it has not recognised (kaiwa_asr, backlog).
constexpr std::size_t kMaxQueuedSamples = 5u * kRate;

struct Shared
{
    std::mutex mutex;
    Status status;
    std::vector<Heard> lines;
};

Shared &shared()
{
    static Shared instance;
    return instance;
}

std::atomic<std::uint64_t> g_currentId{0};
std::atomic<std::uint64_t> g_nextId{0};

/// Only the session that is current speaks: a Watch that has ended may still
/// be finishing, and what it says must not land on the next one's screen.
bool isCurrent(std::uint64_t id)
{
    return id == g_currentId.load();
}

/// A new Watch begins with nothing left from the last: no lines, no status,
/// nothing dropped. The id says whose the state is.
void resetShared(std::uint64_t id)
{
    std::lock_guard lock(shared().mutex);
    g_currentId = id;
    shared().status = {};
    shared().lines.clear();
}

void setStatus(std::uint64_t id, std::string key, std::string detail = {}, bool active = false)
{
    std::lock_guard lock(shared().mutex);
    if (!isCurrent(id))
    {
        return;
    }
    shared().status.key = std::move(key);
    shared().status.detail = std::move(detail);
    shared().status.active = active;
}

/// One run of hearing, from the start of a Watch to its end.
struct Session
{
    std::uint64_t id = 0;
    Options options;
    std::atomic<bool> helperReady{false};
    std::atomic<bool> soundStarted{false};
    std::atomic<bool> stop{false};
    std::mutex audioMutex;
    std::condition_variable audioReady;
    std::deque<std::vector<std::int16_t>> audio;
    std::size_t queued = 0;
    std::mutex applicationMutex;
    std::string application; ///< the application heard; set by the sound's start, read by the answers
    std::thread thread;
    /// Started by prepare(): the helper loads its model while the area is
    /// chosen, and the sound waits until begin() hands over where to listen.
    bool prepared = false;
    std::mutex armMutex;
    std::condition_variable armedChanged;
    bool armed = false;

    [[nodiscard]] std::string applicationName()
    {
        std::lock_guard lock(applicationMutex);
        return application;
    }
};

std::mutex g_sessionMutex;
std::shared_ptr<Session> g_session;
// Sessions told to stop whose threads have not been joined: the next session
// joins them first, so an old one's clean-up never stops a new one's sound.
std::vector<std::shared_ptr<Session>> g_ending;

/// "Listening to ..." is said only when both are true: the helper has loaded
/// its model, and the sound is on. The helper's ready can arrive before or
/// after the sound's start, and after the sound's refusal.
void sayReadyIfBothAreUp(Session &session)
{
    if (session.helperReady && session.soundStarted)
    {
        setStatus(session.id, KaiwaUI::Text::key("watch.hearing.ready"), session.applicationName(), true);
    }
}

void pushAudio(Session &session, std::span<const std::int16_t> samples)
{
    {
        std::lock_guard lock(session.audioMutex);
        session.audio.emplace_back(samples.begin(), samples.end());
        session.queued += samples.size();
        while (session.queued > kMaxQueuedSamples && session.audio.size() > 1)
        {
            session.queued -= session.audio.front().size();
            session.audio.pop_front();
        }
    }
    session.audioReady.notify_one();
}

/// The phrase for what the hearing service said (its message keys,
/// contracts/hearing-service.md).
[[nodiscard]] std::string phraseForFailure(const std::string &failureKey)
{
    if (failureKey == "hearing.permission")
    {
        return KaiwaUI::Text::key("watch.hearing.permission");
    }
    if (failureKey == "hearing.no_application")
    {
        return KaiwaUI::Text::key("watch.hearing.no_application");
    }
    if (failureKey == "hearing.unsupported")
    {
        return KaiwaUI::Text::key("watch.hearing.unsupported");
    }
    return KaiwaUI::Text::key("watch.hearing.failed");
}

/// One answer of the helper (contracts/kaiwa-asr.md): a heard line, a skip,
/// or a refusal.
void handleAnswer(const std::string &text, Session &session, std::atomic<bool> &helperFailed)
{
    const auto answer = nlohmann::json::parse(text, nullptr, false);
    if (answer.is_discarded() || !answer.is_object())
    {
        return;
    }
    if (!answer.value("ok", false))
    {
        const auto error = answer.value("error", nlohmann::json::object());
        LOG_INFO("Hearing: the helper refused: {}\n", error.dump());
        setStatus(session.id, KaiwaUI::Text::key("watch.hearing.failed"),
                  error.value("message", std::string("the speech helper stopped")));
        helperFailed = true;
        return;
    }
    const auto &result = answer["result"];
    const std::string event = result.value("event", std::string());
    if (event == "ready")
    {
        session.helperReady = true;
        sayReadyIfBothAreUp(session);
    }
    else if (event == "line")
    {
        const std::string line = result.value("text", std::string());
        const bool final = result.value("final", false);
        if (!line.empty())
        {
            LOG_INFO("Hearing: heard{} '{}'\n", final ? "" : " (unfinished)", line);
            std::lock_guard lock(shared().mutex);
            if (isCurrent(session.id))
            {
                shared().lines.push_back({line, final});
            }
        }
    }
    else if (event == "dropped")
    {
        std::lock_guard lock(shared().mutex);
        if (isCurrent(session.id))
        {
            shared().status.droppedSeconds += result.value("seconds", 0.0);
        }
    }
}

void run(std::shared_ptr<Session> session)
{
    Options &o = session->options;
    std::error_code ec;
    if (o.helper.empty() || !fs::exists(o.helper, ec))
    {
        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.no_helper"));
        return;
    }
    if (o.modelDir.empty() || !fs::exists(fs::path(o.modelDir) / "model.json", ec))
    {
        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.no_model"), fs::path(o.modelDir).filename().string());
        return;
    }
    setStatus(session->id, KaiwaUI::Text::key("watch.hearing.starting"));

    std::vector<std::string> arguments = {"--model", o.modelDir, "--threads", std::to_string(o.threads)};
    if (o.vadMinSilence > 0.0f)
    {
        arguments.insert(arguments.end(), {"--vad-min-silence", std::to_string(o.vadMinSilence)});
    }
    if (o.vadThreshold > 0.0f)
    {
        arguments.insert(arguments.end(), {"--vad-threshold", std::to_string(o.vadThreshold)});
    }
    if (o.partialInterval > 0.0f)
    {
        arguments.insert(arguments.end(), {"--partial-interval", std::to_string(o.partialInterval)});
    }
    arguments.insert(arguments.end(), {"stream", "--rate", "16000"});
    auto child = Kaiwa::Platform::Child::start(o.helper, arguments);
    if (!child)
    {
        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.failed"), Kaiwa::Platform::Child::lastError());
        return;
    }

    std::atomic<bool> helperFailed{false};
    std::atomic<bool> readerDone{false};
    std::thread reader(
        [&]
        {
            std::string line;
            while (child->readLine(line))
            {
                handleAnswer(line, *session, helperFailed);
            }
            readerDone = true;
            session->audioReady.notify_one();
        });

    // The sound goes to a queue from the system's thread; this thread writes it
    // on, so a slow helper never holds up the system's callback.
    std::string failureKey = "hearing.failed";
    std::string application;
    // The system may call this after run() has returned; it holds the session.
    auto sink = [session](std::span<const std::int16_t> samples, int rate)
    {
        if (rate == kRate && !session->stop)
        {
            pushAudio(*session, samples);
        }
    };
    // A prepared session has its helper loading; the sound waits for the area.
    bool areaChosen = true;
    if (session->prepared)
    {
        std::unique_lock armLock(session->armMutex);
        while (!session->armed && !session->stop)
        {
            session->armedChanged.wait_for(armLock, 100ms);
        }
        areaChosen = session->armed && !session->stop;
    }
    const bool sounding = areaChosen && o.startSound(sink, application, failureKey);
    if (areaChosen)
    {
        {
            std::lock_guard lock(session->applicationMutex);
            session->application = application;
        }
        session->soundStarted = sounding;
        sayReadyIfBothAreUp(*session);
    }
    if (areaChosen && !sounding)
    {
        setStatus(session->id, phraseForFailure(failureKey), application);
    }
    else if (areaChosen)
    {
        // The helper says ready when its model is loaded; until then, starting.
        std::unique_lock lock(session->audioMutex);
        while (!session->stop && !readerDone)
        {
            // A timeout, not a bare wait: readerDone is set without this lock.
            session->audioReady.wait_for(lock, 100ms,
                                         [&] { return session->stop || readerDone || !session->audio.empty(); });
            while (!session->audio.empty() && !session->stop)
            {
                std::vector<std::int16_t> chunk = std::move(session->audio.front());
                session->audio.pop_front();
                session->queued -= chunk.size();
                lock.unlock();
                const bool written = child->write(chunk.data(), chunk.size() * sizeof(std::int16_t));
                lock.lock();
                if (!written)
                {
                    session->stop = true; // the helper has gone
                    if (!helperFailed)
                    {
                        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.failed"), "the speech helper stopped");
                    }
                }
            }
        }
    }

    // Done: no more sound, the helper told the input has ended so that it
    // finishes its last line, a moment to answer, then it is ended if need be.
    if (o.stopSound)
    {
        o.stopSound();
    }
    child->closeInput();
    for (int i = 0; i < 40 && !readerDone; ++i)
    {
        std::this_thread::sleep_for(50ms);
    }
    child.reset(); // a helper still running is ended here, which ends the reader too
    reader.join();
    {
        std::lock_guard lock(shared().mutex);
        if (isCurrent(session->id) && !helperFailed &&
            shared().status.key != KaiwaUI::Text::key("watch.hearing.failed"))
        {
            shared().status.active = false;
        }
    }
}

[[nodiscard]] std::string helperPath(const Settings::SettingsManager &settings)
{
    const std::string given = settings.getString("asr.helper", "");
    if (!given.empty())
    {
        return given;
    }
    const fs::path self(Kaiwa::Platform::Process::selfPath());
#ifdef _WIN32
    // A folder of its own: its ONNX Runtime and the application's share a
    // DLL name (src/kaiwa_asr/CMakeLists.txt).
    return (self.parent_path() / "asr" / "kaiwa_asr.exe").string();
#else
    return (self.parent_path() / "kaiwa_asr").string();
#endif
}
} // namespace

namespace
{
Kaiwa::Platform::Rect g_lastRegion;
bool g_haveRegion = false;
} // namespace

std::string modelName()
{
    const std::string given = Settings::SettingsManager::get().getString("asr.model", "");
    return given.empty() ? std::string("reazonspeech-k2-v2") : given;
}

std::string modelDir()
{
    return Settings::resolveShippedFile("models/asr/" + modelName());
}

std::string modelPins()
{
    return (fs::path(modelDir()) / "model.json").string();
}

std::string modelsRoot()
{
    return (fs::path(Settings::getModelsDir()) / "asr").string();
}

bool modelReady()
{
    return Update::AsrModel::installed(modelDir());
}

namespace
{
/// What the helper is started with, from the settings as they are now.
Options launchOptions()
{
    const auto &settings = Settings::SettingsManager::get();
    Options options;
    options.helper = helperPath(settings);
    options.modelDir = modelDir();
    options.threads = std::max(1, settings.getInt("asr.threads", 1));
    options.vadMinSilence = settings.getFloat("hear.min_silence", 0.25f);
    options.vadThreshold = settings.getFloat("hear.threshold", 0.5f);
    options.partialInterval = settings.getFloat("hear.partial_seconds", 0.5f);
    return options;
}

bool sameLaunch(const Options &a, const Options &b)
{
    return a.helper == b.helper && a.modelDir == b.modelDir && a.threads == b.threads &&
           a.vadMinSilence == b.vadMinSilence && a.vadThreshold == b.vadThreshold &&
           a.partialInterval == b.partialInterval;
}

/// A prepared session whose helper was started with these very options takes
/// over @p options' sound; false when there is none, or the settings changed
/// since (then the helper is started again with them).
bool adoptPrepared(const Options &options)
{
    std::lock_guard lock(g_sessionMutex);
    if (!g_session || !g_session->prepared || g_session->stop || !sameLaunch(g_session->options, options))
    {
        return false;
    }
    {
        std::lock_guard armLock(g_session->armMutex);
        if (g_session->armed)
        {
            return false;
        }
        g_session->options.startSound = options.startSound;
        g_session->options.stopSound = options.stopSound;
        g_session->armed = true;
    }
    g_session->armedChanged.notify_all();
    return true;
}
} // namespace

void startSession(Options options, bool prepared);

void prepare()
{
    if (!modelReady())
    {
        return;
    }
    Options options = launchOptions();
    {
        std::lock_guard lock(g_sessionMutex);
        if (g_session && g_session->prepared && !g_session->armed && !g_session->stop &&
            sameLaunch(g_session->options, options))
        {
            return; // already loading
        }
    }
    startSession(std::move(options), /*prepared=*/true);
}

void prepareWith(Options options)
{
    startSession(std::move(options), /*prepared=*/true);
}

bool armWith(const Options &options)
{
    return adoptPrepared(options);
}

void begin(const Kaiwa::Platform::Rect &region)
{
    g_lastRegion = region;
    g_haveRegion = true;
    const std::string model = modelName();
    Options options = launchOptions();
    options.startSound =
        [region](Kaiwa::Platform::Hearing::Sink sink, std::string &application, std::string &failureKey)
    {
        const auto source = Kaiwa::Platform::Hearing::sourceAt(region);
        if (source.process == 0)
        {
            failureKey = "hearing.no_application";
            return false;
        }
        application = source.name;
        if (!Kaiwa::Platform::Hearing::start(source, std::move(sink)))
        {
            failureKey = Kaiwa::Platform::Hearing::lastError();
            return false;
        }
        return true;
    };
    options.stopSound = [] { Kaiwa::Platform::Hearing::stop(); };
    if (!modelReady())
    {
        // The hotkey asks for the download before it comes here; this is the
        // answer when it was refused or has not finished.
        end();
        const std::uint64_t id = ++g_nextId;
        resetShared(id);
        setStatus(id, KaiwaUI::Text::key("watch.hearing.no_model"), model);
        return;
    }
    if (adoptPrepared(options))
    {
        return; // its helper has been loading since the selection began
    }
    beginWith(std::move(options));
}

void restart()
{
    if (g_haveRegion)
    {
        begin(g_lastRegion);
    }
}

void beginWith(Options options)
{
    startSession(std::move(options), /*prepared=*/false);
}

void startSession(Options options, bool prepared)
{
    end();
    auto session = std::make_shared<Session>();
    session->id = ++g_nextId;
    resetShared(session->id);
    session->prepared = prepared;
    session->options = std::move(options);
    std::vector<std::shared_ptr<Session>> earlier;
    {
        std::lock_guard lock(g_sessionMutex);
        earlier.swap(g_ending);
        g_session = session;
    }
    session->thread = std::thread(
        [session, earlier = std::move(earlier)]
        {
            for (const auto &old : earlier)
            {
                if (old->thread.joinable())
                {
                    old->thread.join();
                }
            }
            if (!session->stop)
            {
                run(session);
            }
        });
}

void end()
{
    std::lock_guard lock(g_sessionMutex);
    if (!g_session)
    {
        return;
    }
    g_session->stop = true;
    g_session->audioReady.notify_all();
    g_session->armedChanged.notify_all();
    // It finishes on its own thread; the next session, or shutdown, joins it,
    // so ending Watch never waits for a helper to say goodbye.
    g_ending.push_back(std::move(g_session));
    g_session = nullptr;
}

void shutdown()
{
    end();
    std::vector<std::shared_ptr<Session>> ending;
    {
        std::lock_guard lock(g_sessionMutex);
        ending.swap(g_ending);
    }
    for (const auto &session : ending)
    {
        if (session->thread.joinable())
        {
            session->thread.join();
        }
    }
}

std::vector<Heard> takeLines()
{
    std::lock_guard lock(shared().mutex);
    std::vector<Heard> lines;
    lines.swap(shared().lines);
    return lines;
}

Status status()
{
    std::lock_guard lock(shared().mutex);
    return shared().status;
}

} // namespace KaiwaUI::WatchHearing
