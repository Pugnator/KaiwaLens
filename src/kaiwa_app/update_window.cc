#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <cstdint>
#include <GLFW/glfw3.h>
#include <algorithm>
#include <future>
#include <mutex>
#include <string>
#include <vector>

#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "ui_text.hh"
#include "kaiwalens.hh"
#include "logger/log.hpp"
#include "dicts/dict_mgmt.hh"
#include "dicts/engine_tables.hh"
#include "dicts/published_corpus.hh"
#include "settings/manager.hh"

#include <atomic>
#include <filesystem>
#include <thread>

#include "metrics/profiler.hh"
#include "kaiwa/platform/process.hh"
#include "ui_tasks.hh"

namespace ui = KaiwaUI::Text;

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
    std::vector<std::string> disabled;
    std::vector<std::string> failed;
    int32_t progress = 0;
    std::string messageKey;
};

UpdateState &state()
{
    static UpdateState global;
    return global;
}

void updateProgressFromCallback(int32_t pct, const char *msg)
{
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.progress = (std::max)(0, (std::min)(pct, 100));
    if (msg != nullptr)
    {
        // The core reports a token (DictManagement::describeProgress); the
        // phrase for it is looked up when the screen draws.
        s.messageKey = ui::keyFor("update.progress.", msg);
    }
}

void markUpdateFinished(const DictManagement::UpdateSummary &summary)
{
    // An update is the only thing that can turn an empty corpus into a
    // populated one, so it is the only thing that invalidates the cached
    // first-run answer (#337).
    invalidateCorpusStateCache();

    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    s.running = false;
    s.hasResult = true;
    s.success = summary.ok;
    s.complete = summary.everythingInstalled();
    // Reported separately, because they mean opposite things to the person
    // reading the screen: a disabled dictionary was skipped on purpose and
    // stays skipped until Settings changes, a failed one is worth retrying.
    s.disabled = summary.disabled;
    s.failed = summary.failed;
    if (summary.ok)
    {
        s.progress = 100;
        // "Nothing failed" is not "everything is here" (#318): a dictionary
        // disabled in settings is skipped and still reports success.
        s.messageKey = s.complete ? ui::key("update.dict.success") : ui::key("update.dict.skipped");
    }
    else
    {
        s.messageKey = ui::key("update.dict.failed");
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
    s.messageKey = ui::key("update.progress.cancelling");
}
} // namespace

bool startDictionaryUpdate()
{
    RECORD_CALL();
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
        s.messageKey = ui::key("update.dict.preparing");
    }

    // markUpdateFinished is what clears `running` and moves the bar to 100.
    // If updateDatabasesDetailed throws, std::async stores the exception in a
    // future nobody ever get()s, so it is discarded in silence and the UI sits
    // on the last reported step for ever — which is exactly how a failed
    // UniDic step presented: "Updating the UniDic", 80%, indefinitely, while
    // the log had already moved on. An unfinished update must end visibly.
    auto worker = std::async(std::launch::async,
                             []()
                             {
                                 try
                                 {
                                     const auto summary = DictManagement::updateDatabasesDetailed(
                                         [](int32_t pct, const char *msg) { updateProgressFromCallback(pct, msg); });
                                     markUpdateFinished(summary);
                                     return summary.ok;
                                 }
                                 catch (const std::exception &e)
                                 {
                                     LOG_INFO("Dictionary update aborted by an exception: {}\n", e.what());
                                     DictManagement::UpdateSummary aborted;
                                     aborted.ok = false; //-V1048
                                     aborted.failed.emplace_back("update");
                                     markUpdateFinished(aborted);
                                     return false;
                                 }
                                 catch (...)
                                 {
                                     LOG_INFO("Dictionary update aborted by an unknown exception\n");
                                     DictManagement::UpdateSummary aborted;
                                     aborted.ok = false; //-V1048
                                     aborted.failed.emplace_back("update");
                                     markUpdateFinished(aborted);
                                     return false;
                                 }
                             });

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.worker = std::move(worker);
    }

    return true;
}

bool isDictionaryUpdateRunning()
{
    RECORD_CALL();
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return s.running;
}

void requestDictionaryUpdateCancel()
{
    RECORD_CALL();
    requestCancel();
}

DictionaryUpdateView getDictionaryUpdateView()
{
    RECORD_CALL();
    auto &s = state();
    std::lock_guard<std::mutex> lock(s.mutex);
    return DictionaryUpdateView{.running = s.running,
                                .cancelRequested = s.cancelRequested,
                                .hasResult = s.hasResult,
                                .success = s.success,
                                .complete = s.complete,
                                .disabled = s.disabled,
                                .failed = s.failed,
                                .progress = s.progress,
                                .messageKey = s.messageKey};
}

bool drawDictionaryUpdateContent(bool showCloseButton)
{
    RECORD_CALL();
    DictionaryUpdateView view = getDictionaryUpdateView();

    int32_t clampedProgress = (std::max)(0, (std::min)(view.progress, 100));
    float progressValue = static_cast<float>(clampedProgress) / 100.0f;
    ImVec2 avail = ImGui::GetContentRegionAvail();
    float progressWidth = avail.x > 0.0f ? avail.x : 320.0f;

    ImGui::TextUnformatted(view.running ? ui::tr("update.dict.heading_running") : ui::tr("update.dict.heading"));
    ImGui::Spacing();

    const std::string progressLabel = ui::fill("common.percent", {{"value", ui::number(clampedProgress)}});
    ImGui::ProgressBar(progressValue, ImVec2(progressWidth, 0.0f), progressLabel.c_str());

    ImGui::Spacing();
    // While the run is going, this is the current step and the only thing
    // there is to say. Once it has finished, the coloured verdict below says
    // the same thing in fewer words, and printing both put the outcome on
    // screen twice in a row (field report, 2026-09-12).
    const bool finished = view.hasResult && !view.running;
    if (!finished && !view.messageKey.empty())
    {
        ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + progressWidth);
        ImGui::TextWrapped("%s", ui::tr(view.messageKey));
        ImGui::PopTextWrapPos();
    }

    if (finished)
    {
        ImGui::Spacing();
        // Three outcomes, not two (#318). A run that skipped dictionaries did
        // not fail, but calling it "complete" is how the first-run screen came
        // to announce a corpus that was mostly absent.
        // From the palette, not literals: the old green/amber/red were mixed
        // for a dark background and lose contrast on paper.
        const ImVec4 green = kaiwaTheme().success;
        const ImVec4 amber = kaiwaTheme().warning;
        const ImVec4 red = kaiwaTheme().danger;
        if (!view.success)
        {
            ImGui::TextColored(red, "%s", ui::tr("update.dict.result_failed"));
            if (!view.failed.empty())
            {
                ImGui::TextDisabled("%s",
                                    ui::fill("update.dict.failed_list", {{"names", ui::list(view.failed)}}).c_str());
            }
        }
        else if (view.complete)
        {
            ImGui::TextColored(green, "%s", ui::tr("update.dict.result_complete"));
        }
        else
        {
            ImGui::TextColored(amber, "%s", ui::tr("update.dict.result_skipped"));
            if (!view.disabled.empty())
            {
                ImGui::TextDisabled("%s",
                                    ui::fill("update.dict.skipped_list", {{"names", ui::list(view.disabled)}}).c_str());
            }
        }
    }

    bool requestClose = false;
    if (showCloseButton)
    {
        ImGui::Spacing();
        ImGui::SetWindowFontScale(0.5f);
        ImGui::BeginDisabled(!view.running);
        if (kaiwaButton(view.cancelRequested ? ui::label("update.dict.cancelling", "update.dict.cancel")
                                             : ui::label("update.dict.cancel"),
                        ImVec2(120.0f, 0.0f)))
        {
            if (!view.cancelRequested)
            {
                requestDictionaryUpdateCancel();
            }
        }
        ImGui::EndDisabled();
        ImGui::SameLine();
        ImGui::BeginDisabled(view.running);
        if (kaiwaButton(ui::label("update.dict.close"), ImVec2(120.0f, 0.0f)))
        {
            requestClose = true;
        }
        ImGui::EndDisabled();
        ImGui::SetWindowFontScale(1.0f);
    }

    return requestClose;
}

namespace
{
/// The pitch accent download (#342): the settings window polls every frame,
/// so the missing-columns probe is cached and refreshed only on demand.
/// The probe opens the corpus, so it runs on the Local lane, never on the
/// UI thread nor under this mutex (2026-10-06); until it answers, nothing
/// is offered.
struct AccentFetchState
{
    std::mutex mutex;
    bool running = false;
    std::string messageKey;
    std::future<bool> worker;
    bool missingCached = false;
    bool missingKnown = false;
    /// A probe is queued or running.
    bool probing = false;
    /// Raised when what is known is dropped: a probe begun before answers
    /// for a corpus that has changed since, and is not kept.
    uint32_t generation = 0;
};

AccentFetchState &accentState()
{
    static AccentFetchState s;
    return s;
}
} // namespace

AccentDataView getAccentDataView()
{
    RECORD_CALL();
    auto &s = accentState();
    AccentDataView view;
    uint32_t probeFor = 0;
    bool probe = false;
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!s.missingKnown && !s.probing)
        {
            s.probing = true;
            probe = true;
            probeFor = s.generation;
        }
        // Checking reads as nothing to offer: the button appears once the
        // corpus has said the accent columns are missing.
        view.refetchable = s.missingKnown && s.missingCached && !s.running;
        view.fetching = s.running;
        view.messageKey = s.messageKey;
    }
    if (probe)
    {
        KaiwaUI::Tasks::run(
            [probeFor]
            {
                bool missing = false;
                try
                {
                    missing = DictManagement::accentDataMissing();
                }
                catch (const std::exception &e)
                {
                    LOG_INFO("Could not check the pitch accent data: {}\n", e.what());
                }
                auto &st = accentState();
                std::lock_guard<std::mutex> lock(st.mutex);
                st.probing = false;
                if (st.generation == probeFor)
                {
                    st.missingCached = missing;
                    st.missingKnown = true;
                }
            });
    }
    return view;
}

bool startAccentDataRefetch()
{
    RECORD_CALL();
    auto &s = accentState();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.running)
        {
            return false;
        }
        s.running = true;
        s.messageKey = ui::key("update.accent.adding");
    }

    auto worker = std::async(std::launch::async,
                             []()
                             {
                                 // The full update path, forced past the (correct)
                                 // up-to-date verdict: recreates the schema with the
                                 // accent columns and re-parses.
                                 const bool ok = DictManagement::updateUniDic(/*force=*/true);
                                 auto &st = accentState();
                                 std::lock_guard<std::mutex> lock(st.mutex);
                                 st.running = false;
                                 // Re-probe rather than assume: a failed run leaves
                                 // the old table, and the offer should return.
                                 st.missingKnown = false;
                                 ++st.generation;
                                 st.messageKey =
                                     ok ? ui::key("update.accent.installed") : ui::key("update.accent.failed");
                                 return ok;
                             });

    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.worker = std::move(worker);
    }
    return true;
}

/* ── The published corpus ─────────────────────────────────────────────
 *
 * The same fetch the game and the phone use (DictManagement::
 * fetchPublishedCorpus); only the manifest differs, and it is a setting so
 * a mirror needs no rebuild. It must be http(s): the vendored libcurl is
 * built without the file protocol, so a file:// manifest fails with
 * `Protocol "file" not supported`. Serving the fixture from a local HTTP
 * server is how this path is exercised offline.
 *
 * A thread rather than std::async: this one is cancellable, and the cancel
 * flag has to outlive the call that set it. std::async's future would also
 * block in its destructor, which on a 277 MB download means the window
 * closing hangs the application.
 */
namespace
{
struct CorpusFetchState
{
    std::mutex mutex;
    std::thread worker;
    std::atomic<bool> running{false};
    std::atomic<bool> cancel{false};
    std::atomic<int32_t> percent{-1};
    bool cancelRequested = false;
    bool hasResult = false;
    bool success = false;
    bool restartNeeded = false;
    bool restartFailed = false;
    /// The restart that installs the download has been asked of the Local
    /// lane: once, not on every frame until it starts.
    std::atomic<bool> restartAsked{false};
    std::string stage;
    std::string error;
};

CorpusFetchState &corpusState()
{
    static CorpusFetchState s;
    return s;
}

std::string corpusManifestUrl()
{
    return Settings::SettingsManager::get().getString("corpus.manifest_url",
                                                      "https://kaiwalens.org/corpus/kaiwa_corpus_manifest.json");
}
} // namespace

namespace
{
struct CorpusOfferState
{
    std::mutex mutex;
    std::atomic<bool> started{false};
    CorpusOfferView view;
    bool noted = false; ///< the tray has said it this run
};

CorpusOfferState &offerState()
{
    static CorpusOfferState s;
    return s;
}
} // namespace

void startCorpusOfferCheck()
{
    RECORD_CALL();
    auto &s = offerState();
    if (s.started.exchange(true))
    {
        return;
    }
    // Detached: one small request, and nothing to cancel. A run that ends
    // before it answers simply never shows the offer.
    std::thread(
        []()
        {
            const std::string corpus = Settings::getMainDatabasePath();
            std::error_code ec;
            if (!std::filesystem::exists(corpus, ec))
            {
                return; // the first-run screen offers the download itself
            }
            CorpusOfferView view;
            // Whether this version can use the corpus at all, before asking
            // the network: the engine refuses one without its tables, and
            // only a newer corpus mends that (spec 038).
            view.required = DictManagement::EngineTables::corpusRefusal(corpus);
            if (!view.required.empty())
            {
                LOG_ERROR("Corpus check: {}\n", DictManagement::EngineTables::refusalMessage(view.required));
            }
            view.installed = DictManagement::installedCorpusVersion(corpus);
            if (!view.required.empty())
            {
                // Said at once: what this version cannot use is known from the
                // file, and the manifest request can take seconds. The size
                // to download follows when it answers.
                auto &st = offerState();
                std::lock_guard lock(st.mutex);
                st.view = view;
            }
            const auto published = DictManagement::readPublishedCorpus(corpusManifestUrl());
            view.checked = published.ok;
            view.published = published.version;
            view.downloadBytes = published.compressedBytes;
            view.newer = published.ok && DictManagement::newerCorpusPublished(view.installed, published.version);
            LOG_INFO("Corpus check: installed {}, published {}: {}\n",
                     view.installed.empty() ? "(not recorded)" : view.installed, view.published,
                     view.newer ? "newer is offered" : "current");
            auto &st = offerState();
            std::lock_guard lock(st.mutex);
            st.view = view;
        })
        .detach();
}

CorpusOfferView getCorpusOfferView()
{
    RECORD_CALL();
    auto &s = offerState();
    std::lock_guard lock(s.mutex);
    return s.view;
}

#ifdef KAIWA_UI_TESTS
void setCorpusOfferForTests(const CorpusOfferView &view)
{
    RECORD_CALL();
    auto &s = offerState();
    s.started.store(true);
    std::lock_guard lock(s.mutex);
    s.view = view;
    s.noted = true;
}
#endif

bool takeCorpusOfferNote()
{
    RECORD_CALL();
    auto &s = offerState();
    std::lock_guard lock(s.mutex);
    if ((!s.view.newer && s.view.required.empty()) || s.noted)
    {
        return false;
    }
    s.noted = true;
    return true;
}

bool corpusBuildFromSourceEnabled()
{
    RECORD_CALL();
    return Settings::SettingsManager::get().getBool("corpus.build_from_source", false);
}

bool startPublishedCorpusFetch()
{
    RECORD_CALL();
    auto &s = corpusState();
    if (s.running.exchange(true))
    {
        return false;
    }
    s.cancel.store(false);
    s.percent.store(-1);
    s.restartAsked.store(false);
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        s.cancelRequested = false;
        s.hasResult = false;
        s.success = false;
        s.restartNeeded = false;
        s.restartFailed = false;
        s.stage = "checking";
        s.error.clear();
    }
    // The previous run's thread is finished - `running` was false - but not
    // yet joined. Joining here rather than in the worker keeps the join off
    // the thread that is exiting.
    if (s.worker.joinable())
    {
        s.worker.join();
    }

    s.worker = std::thread(
        []()
        {
            auto &st = corpusState();
            // Staged, never swapped in live. This process has the corpus
            // open on more connections than can be closed from here, and
            // replacing a SQLite file under them left a corpus that read
            // as empty even with every byte correct (field log, 2026-09-23
            // 11:14). The next start installs it before anything opens it.
            // An exception is this download's failure, shown as any other.
            DictManagement::CorpusFetch result;
            try
            {
                result = DictManagement::fetchPublishedCorpus(
                    corpusManifestUrl(), Settings::getMainDatabasePath(),
                    [](const std::string &stage, int32_t percent)
                    {
                        auto &inner = corpusState();
                        inner.percent.store(percent);
                        std::lock_guard<std::mutex> lock(inner.mutex);
                        inner.stage = stage;
                    },
                    []() { return corpusState().cancel.load(); }, DictManagement::CorpusInstall::AtNextStart);
            }
            catch (const std::exception &e)
            {
                result = DictManagement::CorpusFetch{};
                result.ok = false;
                result.error = e.what();
            }
            {
                std::lock_guard<std::mutex> lock(st.mutex);
                st.hasResult = true;
                st.success = result.ok;
                st.restartNeeded = result.ok && result.pending;
                st.stage = result.ok ? "ready" : "failed";
                st.error = result.error;
            }
            st.running.store(false);
        });
    return true;
}

void shutdownPublishedCorpusFetch()
{
    RECORD_CALL();
    auto &s = corpusState();
    // Cancel first, then join. The transfer stops within one progress
    // callback of the flag; an unpack or an install already under way has
    // no cancellation point and is waited out, which is right - abandoning
    // a half-written corpus is how the next launch finds a database that
    // exists and answers nothing.
    s.cancel.store(true);
    if (s.worker.joinable())
    {
        s.worker.join();
    }
}

void requestPublishedCorpusCancel()
{
    RECORD_CALL();
    auto &s = corpusState();
    if (!s.running.load())
    {
        return;
    }
    s.cancel.store(true);
    std::lock_guard<std::mutex> lock(s.mutex);
    s.cancelRequested = true;
}

PublishedCorpusView getPublishedCorpusView()
{
    RECORD_CALL();
    auto &s = corpusState();
    PublishedCorpusView view;
    view.running = s.running.load();
    view.percent = s.percent.load();
    std::lock_guard<std::mutex> lock(s.mutex);
    view.cancelRequested = s.cancelRequested;
    view.hasResult = s.hasResult;
    view.success = s.success;
    view.restartNeeded = s.restartNeeded;
    view.restartFailed = s.restartFailed;
    view.stage = s.stage;
    view.error = s.error;
    return view;
}

#ifdef KAIWA_UI_TESTS
void setPublishedCorpusForTests(const PublishedCorpusView &view)
{
    RECORD_CALL();
    // The download's state without a download: the screens that draw it are
    // the production ones. Never while a real download runs.
    auto &s = corpusState();
    s.running.store(view.running);
    s.percent.store(view.percent);
    std::lock_guard<std::mutex> lock(s.mutex);
    s.cancelRequested = view.cancelRequested;
    s.hasResult = view.hasResult;
    s.success = view.success;
    s.restartNeeded = view.restartNeeded;
    s.restartFailed = view.restartFailed;
    s.stage = view.stage;
    s.error = view.error;
}
#endif

bool restartKaiwaLens()
{
    RECORD_CALL();
    // The new process starts FIRST and this one exits second, so the new
    // one can briefly find the corpus still held. settleCorpusFiles waits
    // that out; the alternative - exit, then somehow start - has no process
    // left to do the starting. --restarted: the new copy waits for this one
    // to exit rather than taking it for a second KaiwaLens and quitting
    // (main.cc).
    if (!Kaiwa::Platform::Process::relaunchSelf({"--restarted"}))
    {
        LOG_INFO("Restart: could not start a new KaiwaLens (error {})\n", Kaiwa::Platform::Process::lastError());
        return false;
    }
    LOG_INFO("Restart: started a new KaiwaLens to install the staged corpus; exiting\n");
    isAppRunning.store(false);
    return true;
}

bool dictionariesInstallDue(const PublishedCorpusView &view, KaiwaMode mode)
{
    RECORD_CALL();
    // Downloaded, verified, waiting beside the corpus, and not refused a
    // restart already; and the learner not in the middle of something. A
    // capture, a card or the reading strip is waited out.
    return !view.running && view.hasResult && view.success && view.restartNeeded && !view.restartFailed &&
           (mode == KaiwaMode::Idle || mode == KaiwaMode::Settings || mode == KaiwaMode::FirstRun);
}

void installDownloadedDictionaries()
{
    RECORD_CALL();
    // Every frame: the flags, not the strings, are read.
    auto &s = corpusState();
    PublishedCorpusView view;
    view.running = s.running.load();
    {
        std::lock_guard<std::mutex> lock(s.mutex);
        view.hasResult = s.hasResult;
        view.success = s.success;
        view.restartNeeded = s.restartNeeded;
        view.restartFailed = s.restartFailed;
    }
    if (!dictionariesInstallDue(view, kaiwaCurrentMode.load(std::memory_order_relaxed)) ||
        s.restartAsked.exchange(true))
    {
        return;
    }
    LOG_INFO("Corpus: downloaded and staged; restarting to install it\n");
    // Starting a process is not drawing (2026-10-06): the Local lane starts
    // it, after any settings save asked before, so the new copy reads them.
    KaiwaUI::Tasks::run(
        []
        {
            const bool started = restartKaiwaLens();
            auto &st = corpusState();
            std::lock_guard<std::mutex> lock(st.mutex);
            st.restartFailed = !started;
        });
}
