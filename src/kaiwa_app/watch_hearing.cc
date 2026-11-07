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
#include <utility>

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
// Sound waiting for the recognizer beyond this is dropped, oldest first, and the
// recognizer told (skip), so its clock stays honest.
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
    std::atomic<bool> engineReady{false}; ///< the model has loaded
    std::atomic<bool> soundStarted{false};
    std::atomic<bool> stop{false};
    std::mutex audioMutex;
    std::condition_variable audioReady;
    std::deque<std::vector<std::int16_t>> audio;
    std::size_t queued = 0;
    std::size_t droppedSamples = 0; ///< dropped since the last chunk was taken (audioMutex)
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

/// "Listening to ..." is said only when both are true: the model has loaded,
/// and the sound is on. Either can come first, and the sound can be refused.
void sayReadyIfBothAreUp(Session &session)
{
    if (session.engineReady && session.soundStarted)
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
            session.droppedSamples += session.audio.front().size();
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

/// A line the recognizer said: unfinished while the speaker is still talking,
/// then final. It comes on the thread that fed the sound, or on the
/// recognizer's own for an unfinished one.
void handleLine(const KaiwaAsr::Line &line, Session &session)
{
    if (line.text.empty())
    {
        return;
    }
    LOG_INFO("Hearing: heard{} '{}'\n", line.final ? "" : " (unfinished)", line.text);
    std::lock_guard lock(shared().mutex);
    if (isCurrent(session.id))
    {
        shared().lines.push_back(line);
    }
}

void run(std::shared_ptr<Session> session)
{
    Options &o = session->options;
    std::error_code ec;
    if (o.modelDir.empty() || !fs::exists(fs::path(o.modelDir) / "model.json", ec))
    {
        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.no_model"), fs::path(o.modelDir).filename().string());
        return;
    }
    setStatus(session->id, KaiwaUI::Text::key("watch.hearing.starting"));

    // The model loads here, which takes seconds: the sound waits for it, and
    // for the area when the learner is still choosing one (prepare()).
    std::string loadError;
    std::unique_ptr<KaiwaAsr::Recognizer> recognizer =
        o.makeRecognizer ? o.makeRecognizer(o, loadError) : realRecognizer(o, loadError);
    if (!recognizer)
    {
        LOG_INFO("Hearing: the speech model did not load: {}\n", loadError);
        setStatus(session->id, KaiwaUI::Text::key("watch.hearing.failed"), loadError);
        return;
    }
    recognizer->setSink([session](const KaiwaAsr::Line &line) { handleLine(line, *session); });
    session->engineReady = true;
    sayReadyIfBothAreUp(*session);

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
    // A prepared session has its model loaded; the sound waits for the area.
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
        // The sound goes to a queue from the system's thread; this thread
        // feeds it on, so a slow recognizer never holds up the system's callback.
        std::vector<float> floats;
        std::unique_lock lock(session->audioMutex);
        while (!session->stop)
        {
            session->audioReady.wait_for(lock, 100ms, [&] { return session->stop || !session->audio.empty(); });
            while (!session->audio.empty() && !session->stop)
            {
                std::vector<std::int16_t> chunk = std::move(session->audio.front());
                session->audio.pop_front();
                session->queued -= chunk.size();
                const std::size_t dropped = std::exchange(session->droppedSamples, 0);
                lock.unlock();
                if (dropped > 0)
                {
                    recognizer->skip(dropped);
                    std::lock_guard shareLock(shared().mutex);
                    if (isCurrent(session->id))
                    {
                        shared().status.droppedSeconds += static_cast<double>(dropped) / kRate;
                    }
                }
                floats.resize(chunk.size());
                for (std::size_t i = 0; i < chunk.size(); ++i)
                {
                    floats[i] = static_cast<float>(chunk[i]) / 32768.0f;
                }
                recognizer->feed(floats.data(), floats.size());
                lock.lock();
            }
        }
    }

    // Done: no more sound, and the last line, whatever the detector was still
    // waiting for, is said before the recognizer goes.
    if (o.stopSound)
    {
        o.stopSound();
    }
    recognizer->flush();
    recognizer.reset();
    {
        std::lock_guard lock(shared().mutex);
        if (isCurrent(session->id) && shared().status.key != KaiwaUI::Text::key("watch.hearing.failed"))
        {
            shared().status.active = false;
        }
    }
}
} // namespace

namespace
{
Kaiwa::Platform::Rect g_lastRegion;
bool g_haveRegion = false;
} // namespace

namespace
{
std::string baseModel()
{
    const std::string given = Settings::SettingsManager::get().getString("asr.model", "");
    return given.empty() ? std::string("reazonspeech-k2-v2") : given;
}

std::string gpuModel()
{
    return baseModel() + "-gpu";
}

std::string folderOf(const std::string &model)
{
    return Settings::resolveShippedFile("models/asr/" + model);
}
} // namespace

std::string executionProvider()
{
    const std::string chosen = Settings::SettingsManager::get().getString("asr.execution_provider", "auto");
    if (chosen == "cpu" || !runtimeHasDirectML() || !fs::exists(fs::path(folderOf(gpuModel())) / "model.json"))
    {
        return "cpu";
    }
    if (chosen == "directml")
    {
        return "directml";
    }
    if (Update::AsrModel::installed(folderOf(gpuModel())))
    {
        return "directml";
    }
    return Update::AsrModel::installed(folderOf(baseModel())) ? "cpu" : "directml";
}

std::string modelName()
{
    return executionProvider() == "directml" ? gpuModel() : baseModel();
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
    options.modelDir = modelDir();
    options.threads = std::max(1, settings.getInt("asr.threads", 1));
    options.vadMinSilence = settings.getFloat("hear.min_silence", 0.25f);
    options.vadThreshold = settings.getFloat("hear.threshold", 0.5f);
    options.partialInterval = settings.getFloat("hear.partial_seconds", 0.5f);
    options.provider = executionProvider();
    return options;
}

bool sameLaunch(const Options &a, const Options &b)
{
    return a.modelDir == b.modelDir && a.threads == b.threads && a.vadMinSilence == b.vadMinSilence &&
           a.vadThreshold == b.vadThreshold && a.partialInterval == b.partialInterval && a.provider == b.provider;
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
    const auto delivered = std::chrono::steady_clock::now();
    for (auto &line : lines)
    {
        line.deliveredAt = delivered;
    }
    return lines;
}

Status status()
{
    std::lock_guard lock(shared().mutex);
    return shared().status;
}

} // namespace KaiwaUI::WatchHearing
