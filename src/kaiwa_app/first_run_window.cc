/**
 * @file first_run_window.cc
 * @brief First-run dictionary setup (issue #311).
 *
 * The corpus is downloaded, not shipped. That is deliberate: JMdict, KANJIDIC2,
 * KanjiVG, Tatoeba and UniDic carry CC BY-SA / CC BY / GPL-family terms that the
 * application's own MIT licence does not cover, and a built corpus.db3 is very
 * likely a derivative work (see THIRD-PARTY-NOTICES.md and #292). So the corpus
 * is published separately from the installer, under CC BY-SA 4.0 with
 * attribution, which is the condition that section sets for offering one at all.
 *
 * What arrives is now the finished database rather than six source archives and
 * a parse: 277 MB against roughly 800 MB, minutes against tens of minutes, and
 * the same 871 MB corpus at the end either way. The source build is unchanged
 * and still reachable (corpus.build_from_source) - it is the only way to a
 * corpus fresher than the published one, and the only way to one at all when
 * kaiwalens.org cannot be reached. It is simply not what a first run does by
 * itself any more.
 *
 * The licence panel below stays exactly as it was. The data carries the same
 * terms whichever way it arrives; downloading it already assembled changes the
 * transport, not the licence.
 *
 * Before this existed, a fresh install opened a working overlay on top of an
 * empty database: every lookup threw internally, was swallowed, and returned
 * nothing. The only hint was one line on the installer's final page, which is
 * gone the moment it is dismissed. To a new user that is indistinguishable from
 * broken software.
 *
 * This screen appears when the corpus is missing, states what will be
 * downloaded and roughly how large it is, shows the data licences for
 * acceptance, and then reuses the existing update machinery for the download so
 * there is exactly one implementation of that.
 */

#include "imgui.h"
#include "backends/imgui_impl_glfw.h"
#include "backends/imgui_impl_opengl3.h"
#include "glad/glad.h"
#include <GLFW/glfw3.h>

#include <atomic>
#include <cstdint>
#include <exception>
#include <optional>
#include <string>
#include <vector>

#include "kaiwa_app.hh"
#include "kaiwa_theme.hh"
#include "kaiwalens.hh"
#include "logger/log.hpp"
#include "settings/manager.hh"
#include "ui_tasks.hh"
#include "ui_text.hh"
#include "metrics/profiler.hh"
#include "window_show.hh"

namespace ui = KaiwaUI::Text;

namespace
{
/// Phrase keys, both: the names and licences read in every language.
struct DataSource
{
    const char *name;
    const char *licence;
};

// Kept in step with THIRD-PARTY-NOTICES.md and the Settings licence panel.
// EDRDG asks that applications using JMdict and KANJIDIC acknowledge them
// visibly; this is the point at which the user actually agrees to the terms.
constexpr DataSource kSources[] = {
    {ui::key("setup.source.jmdict"), ui::key("setup.licence.jmdict")},
    {ui::key("setup.source.kanjidic"), ui::key("setup.licence.kanjidic")},
    {ui::key("setup.source.kanjivg"), ui::key("setup.licence.kanjivg")},
    {ui::key("setup.source.tatoeba"), ui::key("setup.licence.tatoeba")},
    // BSD-3-Clause arm (#292): the data is read, no UniDic code is linked.
    {ui::key("setup.source.unidic"), ui::key("setup.licence.unidic")},
    {ui::key("setup.source.wordnet"), ui::key("setup.licence.wordnet")},
};

bool g_licenceAccepted = false;
/// The published-corpus download, which is what the primary button starts.
bool g_downloadStarted = false;
/// The source build. A separate flag, deliberately: the two jobs report
/// differently, can both have run in one sitting, and a single "started"
/// flag showed the download's progress card above the source build's.
bool g_sourceBuildStarted = false;
bool g_dismissed = false;
/// A phrase key for the line under the actions; empty for none.
std::string g_statusKey;
/// The download's result on screen has had the corpus asked again. The
/// download does not invalidate the answer itself, as the source build does.
bool g_downloadResultChecked = false;

/// What the corpus holds, as the last check found it.
///
/// Deliberately checks JMdict specifically rather than "is the file present":
/// #312 showed that a wrong path produces an empty database that exists, so
/// file presence proves nothing about whether lookups will work.
///
/// Cached, because firstRunSetupNeeded() below is evaluated by the render
/// loop on every frame (main.cc) and the underlying check opens its own
/// read-only connection to a corpus that may be approaching a gigabyte.
/// Uncached this cost ~48 ms per frame and capped the whole application near
/// 20 fps while idle — the app looked hung, and the snippet worker's queries
/// were starved by the render thread reopening the same database 35 times a
/// second.
///
/// And checked on the Local lane, never here: even once, each probe opens
/// the corpus and may wait five seconds on a lock (corpusTablesEmpty), and
/// the UI thread only draws (owner, 2026-10-06). Until the check answers,
/// nothing is decided - the setup screen is not raised on a guess.
///
/// The answer only changes when a dictionary update installs JMdict, which
/// the application performs itself, so invalidation has exactly one trigger
/// (invalidateCorpusStateCache) rather than needing to be polled for.
struct CorpusCheck
{
    /// Phrase keys of the required dictionaries the corpus does not hold.
    std::vector<std::string> missing;
    /// JMdict itself is missing, as against some other dictionary: a first
    /// run rather than an interrupted one.
    bool nothingInstalled = false;
};

/// The last answer, and the generation it answers. UI thread only.
std::optional<CorpusCheck> g_corpusCheck;
std::uint64_t g_corpusCheckFor = 0;
/// The generation a check is running for on the Local lane; 0 for none.
std::uint64_t g_corpusCheckRunning = 0;
/// Raised by invalidateCorpusStateCache. Atomic: the source build calls it
/// from its own worker when it ends (update_window.cc, markUpdateFinished).
std::atomic<std::uint64_t> g_corpusGeneration{1};

/// The one readiness policy.
///
/// Startup, the missing-dictionary list on the setup screen and the
/// completion verdict used to each carry their own idea of what the corpus
/// needs: startup counted enabled dictionaries and included KanjiVG;
/// completion required JMdict, KANJIDIC and UniDic unconditionally and
/// forgot KanjiVG. Turning UniDic off in Settings therefore skipped its
/// download and then left the screen saying "Setup is not finished" for
/// ever (repo review 2026-09-14, R05). This table is now the only
/// definition, and every question below is asked of it.
///
/// A dictionary is required when it is enabled in Settings, or when it is
/// mandatory. Only JMdict is mandatory: without it there is nothing to look
/// up and every screen is empty, so switching it off is not a choice the
/// setup screen can honour. Anything else switched off in Settings is not
/// missing - it was declined - and prompting for it would be a screen the
/// user could never dismiss for good. TATOEBA_AUDIO ships disabled, so the
/// distinction is load-bearing rather than hypothetical.
struct RequiredDictionary
{
    const char *settingsName;
    const char *displayName; ///< a phrase key
    bool (*isEmpty)();
    bool mandatory;
};

// KanjiVG earns its place: without it the stroke widget and the game's
// Cut mechanic have nothing to draw, which reads as a broken feature
// rather than as a missing dictionary.
constexpr RequiredDictionary kRequiredDictionaries[] = {
    {"JMDICT", ui::key("setup.dict.jmdict"), &DictManagement::isJmDictEmpty, true},
    {"KANJIDICT", ui::key("setup.dict.kanjidic"), &DictManagement::isKanjiEmpty, false},
    {"KANJI_VG", ui::key("setup.dict.kanjivg"), &DictManagement::isKanjiVGEmpty, false},
    {"UNIDIC", ui::key("setup.dict.unidic"), &DictManagement::isUniDicEmpty, false},
};

bool dictionaryRequired(const RequiredDictionary &dictionary)
{
    return dictionary.mandatory ||
           Settings::SettingsManager::get().getDictionarySettings(dictionary.settingsName).enabled;
}

/// Every required dictionary the corpus does not hold, and whether JMdict
/// is among them. Each probe opens the corpus: the Local lane's work only.
///
/// The setup screen verifies each dictionary it promises (#318). Checking
/// JMdict alone was not enough: a run that installed JMdict and skipped
/// everything else reported "Dictionaries are ready". updateDatabases() also
/// returns true when a dictionary is skipped, so the result flag cannot
/// distinguish "installed everything" from "installed one thing" — the state
/// has to be read back per dictionary.
///
/// The same table as startup, so the two cannot disagree: a dictionary the
/// user turned off is skipped by the run AND absent from this list, and the
/// screen says "ready, with some skipped" rather than "not finished".
CorpusCheck checkCorpus()
{
    CorpusCheck check;
    for (const auto &dictionary : kRequiredDictionaries)
    {
        if (dictionaryRequired(dictionary) && dictionary.isEmpty())
        {
            check.missing.emplace_back(dictionary.displayName);
            check.nothingInstalled = check.nothingInstalled || dictionary.isEmpty == &DictManagement::isJmDictEmpty;
        }
    }
    return check;
}

/// The corpus as last checked, or nullptr while the check that would say
/// is still running. Asks for one when there is no answer for the current
/// generation; one check at a time, and an answer that arrives after the
/// corpus changed again is dropped for the next one.
const CorpusCheck *corpusCheck()
{
    const std::uint64_t generation = g_corpusGeneration.load(std::memory_order_acquire);
    if (g_corpusCheck.has_value() && g_corpusCheckFor == generation)
    {
        return &*g_corpusCheck;
    }
    if (g_corpusCheckRunning != generation)
    {
        g_corpusCheckRunning = generation;
        KaiwaUI::Tasks::run(
            [generation]
            {
                CorpusCheck check;
                try
                {
                    check = checkCorpus();
                }
                catch (const std::exception &e)
                {
                    // Unanswerable is "present", as corpusTablesEmpty has it:
                    // a screen raised on a failed question would not go away.
                    LOG_INFO("Could not check the corpus for the setup screen: {}\n", e.what());
                }
                KaiwaUI::Tasks::post(
                    [generation, check]
                    {
                        if (g_corpusCheckRunning == generation)
                        {
                            g_corpusCheckRunning = 0;
                        }
                        if (generation == g_corpusGeneration.load(std::memory_order_acquire))
                        {
                            g_corpusCheck = check;
                            g_corpusCheckFor = generation;
                        }
                    });
            });
    }
    return nullptr;
}

/// The product's face, in the game's visual language: paper tiles carrying
/// ink glyphs, with gold for the one thing that matters.
///
/// KaiwaLens is 会話 - conversation - read through a lens, so the lens IS
/// the third element: two paper tiles joined by gold arrows, then a gold
/// ring where a third tile would go.
void drawKaiwaBanner()
{
    const KaiwaPalette &p = kaiwaTheme();
    ImDrawList *draw = ImGui::GetWindowDrawList();
    ImFont *font = ImGui::GetFont();

    constexpr float kTile = 62.0f;
    constexpr float kGap = 20.0f;
    constexpr float kLens = 30.0f; // ring radius
    const float bandW = kTile * 2 + kGap * 2 + kLens * 2;

    const float cx = ImGui::GetWindowPos().x + ImGui::GetWindowSize().x * 0.5f;
    const float top = ImGui::GetCursorScreenPos().y + 4.0f;

    float x = cx - bandW * 0.5f;
    const char *tiles[] = {"\xE4\xBC\x9A", "\xE8\xA9\xB1"}; // 会 話
    for (int32_t i = 0; i < 2; ++i)
    {
        const ImVec2 a(x, top);
        const ImVec2 b(x + kTile, top + kTile);
        // A soft drop, so the tile reads as an object on the ground rather
        // than a rectangle painted onto it.
        draw->AddRectFilled(ImVec2(a.x, a.y + 3.0f), ImVec2(b.x, b.y + 3.0f),
                            ImGui::GetColorU32(ImVec4(0, 0, 0, 0.18f)), 8.0f);
        draw->AddRectFilled(a, b, ImGui::GetColorU32(p.surface), 8.0f);
        draw->AddRect(a, b, ImGui::GetColorU32(p.line), 8.0f);
        const float glyph = kTile * 0.70f;
        const ImVec2 sz = font->CalcTextSizeA(glyph, FLT_MAX, 0.0f, tiles[i]);
        draw->AddText(font, glyph, ImVec2(a.x + (kTile - sz.x) * 0.5f, a.y + (kTile - sz.y) * 0.5f),
                      ImGui::GetColorU32(p.ink), tiles[i]);
        x += kTile + kGap;
    }

    // The lens: a gold ring with a short handle, centred on the tile band.
    const ImVec2 lensC(x + kLens, top + kTile * 0.5f);
    draw->AddCircleFilled(lensC, kLens - 3.0f, ImGui::GetColorU32(ImVec4(p.accent.x, p.accent.y, p.accent.z, 0.10f)),
                          32);
    draw->AddCircle(lensC, kLens - 3.0f, ImGui::GetColorU32(p.accent), 32, 3.0f);
    const float d = (kLens - 3.0f) * 0.7071f;
    draw->AddLine(ImVec2(lensC.x + d, lensC.y + d), ImVec2(lensC.x + d + 12.0f, lensC.y + d + 12.0f),
                  ImGui::GetColorU32(p.accent), 4.0f);

    const char *title = "KaiwaLens";
    constexpr float titleSize = 34.0f;
    const ImVec2 titleSz = font->CalcTextSizeA(titleSize, FLT_MAX, 0.0f, title);
    draw->AddText(font, titleSize, ImVec2(cx - titleSz.x * 0.5f, top + kTile + 16.0f), ImGui::GetColorU32(p.ink),
                  title);

    const char *latin = ui::tr("setup.tagline");
    constexpr float latinSize = 13.0f;
    const ImVec2 latinSz = font->CalcTextSizeA(latinSize, FLT_MAX, 0.0f, latin);
    draw->AddText(font, latinSize, ImVec2(cx - latinSz.x * 0.5f, top + kTile + 56.0f), ImGui::GetColorU32(p.inkSoft),
                  latin);

    // Reserve the space actually painted; the drawlist does not advance the
    // cursor, and every widget below depends on this being right.
    ImGui::Dummy(ImVec2(0, kTile + 82.0f));
}

/// "Checking…" where a verdict on the corpus will be, while its check runs.
void drawChecking()
{
    ImGui::TextDisabled("%s", ui::tr("setup.checking"));
}
} // namespace

bool firstRunSetupNeeded()
{
    RECORD_CALL();
    if (g_dismissed)
    {
        return false;
    }
    // Not known yet is not needed yet: the screen is raised on an answer.
    const CorpusCheck *check = corpusCheck();
    return check != nullptr && !check->missing.empty();
}

bool corpusStateKnown()
{
    RECORD_CALL();
    return corpusCheck() != nullptr;
}

void invalidateCorpusStateCache()
{
    RECORD_CALL();
    g_corpusGeneration.fetch_add(1, std::memory_order_acq_rel);
}

DictionaryState dictionaryState()
{
    RECORD_CALL();
    // Not known yet reads as Ready: the callers only ever warn, and a
    // warning on a guess is worse than none for the moment the check takes.
    const CorpusCheck *check = corpusCheck();
    if (check == nullptr || check->missing.empty())
    {
        return DictionaryState::Ready;
    }
    return check->nothingInstalled ? DictionaryState::Missing : DictionaryState::Incomplete;
}

void reopenFirstRunSetup()
{
    RECORD_CALL();
    g_dismissed = false;
    g_statusKey.clear();
}

void drawKaiwa_firstRunWindow()
{
    RECORD_CALL();
    auto &settings = Settings::SettingsManager::get();
    if (!g_licenceAccepted)
    {
        g_licenceAccepted = settings.isDictionaryLicenceAccepted();
    }

    if (glfwGetWindowAttrib(overlayWindow, GLFW_DECORATED) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_DECORATED, GLFW_TRUE);
    }
    glfwSetWindowAttrib(overlayWindow, GLFW_RESIZABLE, GLFW_TRUE);

    if (glfwGetWindowAttrib(overlayWindow, GLFW_VISIBLE) == GLFW_FALSE)
    {
        glfwSetWindowAttrib(overlayWindow, GLFW_MOUSE_PASSTHROUGH, GLFW_FALSE);
        // 640 was too short for this screen the moment the licence list
        // grew, and the thing that fell off the bottom was the only button
        // that does anything. The layout below no longer depends on this
        // number being right - the actions are pinned - but the default
        // should still show the whole page without scrolling.
        centerWindowOnCursorMonitor(overlayWindow, 780, 760);
        restoreAndShow(overlayWindow);
        glfwFocusWindow(overlayWindow);
    }
    glfwSetWindowOpacity(overlayWindow, 0.95f);

    {
        int32_t fbW = 0, fbH = 0, wW = 0, wH = 0;
        glfwGetFramebufferSize(overlayWindow, &fbW, &fbH);
        glfwGetWindowSize(overlayWindow, &wW, &wH);
        if (fbW <= 0 || fbH <= 0 || wW <= 0 || wH <= 0)
        {
            return;
        }
    }

    kaiwaClearToGround();
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize, ImGuiCond_Always);
    ImGui::SetNextWindowPos(ImVec2(0, 0), ImGuiCond_Always);

    const ImGuiWindowFlags kFlags =
        ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoCollapse;

    ImGui::Begin(ui::label("setup.title", "KaiwaLensSetup"), nullptr, kFlags);

    drawKaiwaBanner();

    // The atlas is built at 2x and every screen scales back down (see the
    // font rig in main.cc). This screen never did, which is most of why it
    // read as unfinished: body copy was rendering at roughly 42px.
    ImGui::SetWindowFontScale(0.5f);

    const DictionaryUpdateView updateView = getDictionaryUpdateView();
    const PublishedCorpusView corpusView = getPublishedCorpusView();
    const bool downloading = g_downloadStarted || corpusView.running;
    const bool building = g_sourceBuildStarted || updateView.running;
    if (!corpusView.hasResult)
    {
        // The next download's result is asked about afresh.
        g_downloadResultChecked = false;
    }

    if (!downloading && !building)
    {
        // Everything above the actions scrolls; the actions themselves are
        // pinned below. Enlarging the window was the immediate fix for the
        // Download button falling off the bottom, but it only moves the
        // cliff: this window is user-resizable, and the next small laptop
        // puts the button back out of reach. A pinned action row cannot be
        // pushed off by content at any size.
        //
        // The footer is measured, not guessed. The buttons are a fixed 40px
        // (they are given an explicit size), and the checkbox and its hint
        // scale with the font.
        const ImGuiStyle &style = ImGui::GetStyle();
        float footerHeight = 40.0f                                // the action row
                             + ImGui::GetFrameHeightWithSpacing() // I accept ...
                             + style.ItemSpacing.y * 3.0f + 8.0f; // separator, breathing
        if (!g_licenceAccepted)
        {
            // "Accept the licences above to enable the download." only
            // appears while it is true, so the room for it is only
            // reserved while it is there.
            footerHeight += ImGui::GetTextLineHeightWithSpacing();
        }

        ImGui::BeginChild("##setupBody", ImVec2(0, -footerHeight));
        // A child window carries its own font scale, so without this the
        // body renders at full atlas size - twice everything around it.
        // Same reason kaiwaBeginCard takes a bodyScale.
        ImGui::SetWindowFontScale(0.5f);

        // A first run and an interrupted one need different words; which
        // this is, is the corpus check's to say. Opened from the tray before
        // it has answered, the page says it is checking rather than guess.
        const CorpusCheck *check = corpusCheck();
        if (check == nullptr)
        {
            drawChecking();
        }
        else if (check->nothingInstalled)
        {
            ImGui::TextWrapped("%s", ui::tr("setup.intro"));
        }
        else
        {
            // The interrupted case. Saying "welcome" to somebody who already
            // downloaded most of a corpus is how a resume reads as a reset.
            //
            // The promise differs by road, so the sentence does too. The
            // source build resumes and keeps what is installed; the download
            // is one complete file that replaces whatever is there. Telling
            // somebody their half-built corpus will be kept and then
            // replacing it is a small lie the next screen would expose.
            ImGui::TextWrapped("%s", corpusBuildFromSourceEnabled() ? ui::tr("setup.resume_with_sources")
                                                                    : ui::tr("setup.resume"));
            ImGui::Spacing();
            kaiwaStatusText(KaiwaStatus::Warning, std::string_view(ui::tr("setup.still_missing")));
            for (const auto &name : check->missing)
            {
                ImGui::Bullet();
                ImGui::SameLine();
                ImGui::TextUnformatted(ui::tr(name));
            }
        }
        ImGui::Spacing();
        // An honest number matters more than a reassuring one: this is a long
        // download and users who are surprised by it mid-way tend to kill it.
        // Both numbers, because they are different questions - what crosses
        // the connection, and what stays on the disk afterwards.
        ImGui::TextWrapped("%s", ui::tr("setup.size"));

        kaiwaSectionHeader(ui::tr("setup.licences_heading"));

        // No fixed height: at 168px this card scrolled internally and hid
        // JMdict, KANJIDIC and KanjiVG - the three the user is most likely
        // to want to read, and EDRDG asks that they be shown. A card that
        // sizes to its contents cannot hide any of them, and the page
        // around it scrolls instead.
        if (kaiwaBeginCard("Licences"))
        {
            const KaiwaPalette &p = kaiwaTheme();
            for (const auto &source : kSources)
            {
                ImGui::PushStyleColor(ImGuiCol_Text, p.accentText);
                ImGui::Bullet();
                ImGui::PopStyleColor();
                ImGui::SameLine();
                ImGui::TextUnformatted(ui::tr(source.name));
                ImGui::Indent();
                ImGui::TextDisabled("%s", ui::tr(source.licence));
                ImGui::Unindent();
            }
        }
        kaiwaEndCard();

        ImGui::Spacing();
        kaiwaHint(ui::tr("setup.terms_note"));
        ImGui::EndChild();

        ImGui::Separator();
        ImGui::Spacing();

        // The acceptance travels with the buttons rather than with the
        // licences it refers to: it is the gate on the action, and a gate
        // the reader has to scroll back to find is a gate they will report
        // as a disabled button with no explanation.
        bool accepted = g_licenceAccepted;
        if (ImGui::Checkbox(ui::label("setup.accept"), &accepted))
        {
            g_licenceAccepted = accepted;
            settings.setDictionaryLicenceAccepted(accepted);
            KaiwaUI::Tasks::saveSettings();
        }

        ImGui::Spacing();
        if (!g_licenceAccepted)
        {
            ImGui::BeginDisabled();
        }
        if (kaiwaPrimaryButton(ui::label("setup.download"), ImVec2(230, 40)))
        {
            if (startPublishedCorpusFetch())
            {
                g_downloadStarted = true;
                g_statusKey.clear();
            }
            else
            {
                g_statusKey = ui::key("setup.status.download_not_started");
            }
        }

        // The older road, shown only when it has been asked for. It ends at
        // the same corpus; it costs roughly 800 MB and a parse to get there,
        // and is worth it when the published corpus is too old or its host
        // is unreachable.
        if (corpusBuildFromSourceEnabled())
        {
            ImGui::SameLine();
            if (kaiwaSecondaryButton(ui::label("setup.build_from_sources"), ImVec2(190, 40)))
            {
                if (startDictionaryUpdate())
                {
                    g_sourceBuildStarted = true;
                    g_statusKey.clear();
                }
                else
                {
                    g_statusKey = ui::key("setup.status.build_not_started");
                }
            }
        }
        if (!g_licenceAccepted)
        {
            ImGui::EndDisabled();
        }

        ImGui::SameLine();
        if (kaiwaSecondaryButton(ui::label("setup.not_now"), ImVec2(130, 40)))
        {
            // Dismiss for this session only. Nothing is marked as done, because
            // nothing was done — the next launch asks again, and Settings ->
            // Download the current corpus remains available in the meantime.
            g_dismissed = true;
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        }

        if (!g_licenceAccepted)
        {
            ImGui::Spacing();
            kaiwaHint(ui::tr("setup.accept_hint"));
        }
    }
    else if (downloading)
    {
        // One file, four steps, and only the first of them has a size to
        // report. Naming the step is what keeps a bar that stops moving at
        // 100% from looking like a hang: verifying a 277 MB archive and
        // unpacking it to 871 MB both take a while with nothing to count.
        // The stage is a token the download reports (research R17 F11);
        // each has its sentence in update.corpus.*.
        const std::string stageKey = ui::keyFor("update.corpus.", corpusView.stage);
        ImGui::TextWrapped("%s", !corpusView.stage.empty() && ui::has(stageKey) ? ui::tr(stageKey)
                                                                                : ui::tr("setup.stage.default"));
        ImGui::Spacing();

        if (kaiwaBeginCard("Progress"))
        {
            if (corpusView.percent >= 0)
            {
                ImGui::ProgressBar(static_cast<float>(corpusView.percent) / 100.0f, ImVec2(-FLT_MIN, 0));
            }
            else
            {
                // An indeterminate step. A full bar would claim it is done
                // and an empty one that nothing is happening; neither is true.
                ImGui::ProgressBar(-1.0f * static_cast<float>(ImGui::GetTime()), ImVec2(-FLT_MIN, 0),
                                   ui::tr("setup.working"));
            }
            // The stage used to be echoed here as its internal token
            // ("downloading"); the sentence above already names it, in the
            // learner's language (spec 024).
        }
        kaiwaEndCard();

        ImGui::Spacing();
        auto dismiss = []()
        {
            g_dismissed = true;
            kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
        };

        if (corpusView.running)
        {
            if (corpusView.cancelRequested)
            {
                ImGui::TextDisabled("%s", ui::tr("setup.cancelling"));
            }
            else if (kaiwaSecondaryButton(ui::label("setup.cancel"), ImVec2(130, 38)))
            {
                requestPublishedCorpusCancel();
            }
        }
        else if (corpusView.hasResult && corpusView.success && corpusView.restartNeeded)
        {
            // Downloaded, verified, and waiting beside the old corpus. The
            // readiness check below would say "missing" here and be right:
            // nothing is installed until the restart, by design. Asking it
            // anyway is how the screen came to report a failure directly
            // under a bar reading 100% (2026-09-23). It goes in at once:
            // KaiwaLens restarts to install it (installDownloadedDictionaries).
            if (corpusView.restartFailed)
            {
                kaiwaStatusText(KaiwaStatus::Danger, std::string_view(ui::tr("setup.status.restart_failed")));
                ImGui::Spacing();
                if (kaiwaSecondaryButton(ui::label("setup.close"), ImVec2(130, 40)))
                {
                    dismiss();
                }
            }
            else
            {
                ImGui::TextWrapped("%s", ui::tr("update.corpus.installing"));
            }
        }
        else if (corpusView.hasResult && !g_downloadResultChecked)
        {
            // Same rule as the source build below: the run's own verdict
            // explains what happened, the corpus decides whether the user
            // can get on with it. A download can report success and still
            // leave a database that answers nothing. So the corpus is asked
            // again, once for this result and off this thread; the verdict
            // waits for the answer.
            g_downloadResultChecked = true;
            invalidateCorpusStateCache();
            drawChecking();
        }
        else if (corpusView.hasResult && corpusCheck() == nullptr)
        {
            drawChecking();
        }
        else if (corpusView.hasResult)
        {
            const auto &missing = corpusCheck()->missing;
            const bool usable = corpusView.success && missing.empty();

            if (usable)
            {
                kaiwaStatusText(KaiwaStatus::Success, std::string_view(ui::tr("setup.ready")));
                ImGui::Spacing();
                if (kaiwaPrimaryButton(ui::label("setup.start"), ImVec2(240, 40)))
                {
                    dismiss();
                }
            }
            else
            {
                kaiwaStatusText(KaiwaStatus::Danger, std::string_view(ui::tr("setup.not_installed")));
                if (!corpusView.error.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextWrapped("%s", corpusView.error.c_str());
                }
                else if (!missing.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted(ui::tr("setup.still_missing"));
                    for (const auto &name : missing)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(ui::tr(name));
                    }
                }

                ImGui::Spacing();
                if (kaiwaPrimaryButton(ui::label("setup.retry"), ImVec2(130, 38)))
                {
                    g_downloadStarted = startPublishedCorpusFetch();
                }
                // The fallback that is actually different, rather than the
                // same request again: a download that cannot reach the host
                // will not succeed on the third press either, and the source
                // archives live on six other sites.
                if (corpusBuildFromSourceEnabled())
                {
                    ImGui::SameLine();
                    if (kaiwaSecondaryButton(ui::label("setup.build_from_sources"), ImVec2(190, 38)))
                    {
                        if (startDictionaryUpdate())
                        {
                            g_downloadStarted = false;
                            g_sourceBuildStarted = true;
                        }
                    }
                }
                ImGui::SameLine();
                if (kaiwaSecondaryButton(ui::label("setup.close"), ImVec2(130, 38)))
                {
                    dismiss();
                }
            }
        }
    }
    else
    {
        ImGui::TextWrapped("%s", ui::tr("setup.building"));
        ImGui::Spacing();

        // Sizes itself to the progress text, however many lines it runs to.
        // It was fixed at 170px, which clipped the current-step line behind a
        // scrollbar the moment the message wrapped.
        if (kaiwaBeginCard("Progress"))
        {
            drawDictionaryUpdateContent(false);
        }
        kaiwaEndCard();

        ImGui::Spacing();
        if (updateView.running)
        {
            if (updateView.cancelRequested)
            {
                ImGui::TextDisabled("%s", ui::tr("setup.cancelling"));
            }
            else if (kaiwaSecondaryButton(ui::label("setup.cancel"), ImVec2(130, 38)))
            {
                requestDictionaryUpdateCancel();
            }
        }
        else if (updateView.hasResult && corpusCheck() == nullptr)
        {
            // The run invalidated the last answer as it ended
            // (markUpdateFinished); the verdict below waits for the corpus
            // as the run left it.
            drawChecking();
        }
        else if (updateView.hasResult)
        {
            // Report what actually happened. A partially built corpus must not
            // present itself as ready, so success is judged by re-reading the
            // dictionary state rather than by trusting the result flag.
            // Two independent checks, deliberately. updateView.complete is
            // what the run reports; the corpus check re-reads the corpus
            // itself. A run can report success and leave nothing usable —
            // that is the whole of #312 — so the screen believes the data,
            // and uses the run's report only to explain what happened.
            const auto &missing = corpusCheck()->missing;
            // Whether the user can get on with it is a question about the
            // corpus, not about the run: an install with everything it needs
            // is usable even when the run skipped a dictionary the user had
            // turned off. Requiring `complete` here as well is what put a red
            // "Update failed." directly under the card that had just reported
            // a successful run with one skip (field report, 2026-09-12).
            const bool usable = updateView.success && missing.empty();

            // The card above reports what the run did. This says what the
            // corpus is, and what to do about it — the two are different
            // claims, and repeating the run's verdict here is what made the
            // screen say the same sentence four times over.
            auto dismiss = []()
            {
                g_dismissed = true;
                kaiwaCurrentMode.store(KaiwaMode::Idle, std::memory_order_relaxed);
            };

            if (usable)
            {
                const bool skipped = !updateView.complete;
                ImGui::PushStyleColor(ImGuiCol_Text, skipped ? kaiwaTheme().warning : kaiwaTheme().success);
                ImGui::TextUnformatted(skipped ? ui::tr("setup.ready_with_skips") : ui::tr("setup.ready"));
                ImGui::PopStyleColor();

                // Named, because "some" is not something the user can act on.
                // These were skipped on purpose and will keep being skipped
                // until Settings says otherwise, so Retry is not the answer
                // and is not offered (#318).
                if (skipped && !updateView.disabled.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted(ui::tr("setup.skipped_list"));
                    for (const auto &name : updateView.disabled)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(name.c_str());
                    }
                    kaiwaHint(ui::tr("setup.skipped_hint"));
                }

                ImGui::Spacing();
                if (kaiwaPrimaryButton(ui::label("setup.start"), ImVec2(240, 40)))
                {
                    dismiss();
                }
            }
            else
            {
                // Say what happened, once. The reasoning behind how the update
                // behaves on failure is a design decision, not news for the
                // person looking at the screen (field report, 2026-09-06).
                kaiwaStatusText(KaiwaStatus::Danger, std::string_view(ui::tr("setup.not_finished")));
                if (!missing.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted(ui::tr("setup.still_missing"));
                    for (const auto &name : missing)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(ui::tr(name));
                    }
                }
                // What the run itself reported, which names causes the corpus
                // cannot: a download that was attempted and failed is worth
                // retrying, and is listed apart from the deliberate skips
                // below, which Retry cannot change (#318).
                if (!updateView.failed.empty())
                {
                    ImGui::Spacing();
                    ImGui::TextUnformatted(ui::tr("setup.failed_list"));
                    for (const auto &name : updateView.failed)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(name.c_str());
                    }
                }
                if (!updateView.disabled.empty())
                {
                    // The reason lives in the heading rather than in a sentence
                    // under the list: these were skipped because they are off in
                    // Settings, and Retry alone will not change that (#318).
                    ImGui::Spacing();
                    ImGui::TextUnformatted(ui::tr("setup.skipped_list"));
                    for (const auto &name : updateView.disabled)
                    {
                        ImGui::Bullet();
                        ImGui::SameLine();
                        ImGui::TextUnformatted(name.c_str());
                    }
                }

                ImGui::Spacing();
                if (kaiwaPrimaryButton(ui::label("setup.retry"), ImVec2(130, 38)))
                {
                    g_sourceBuildStarted = startDictionaryUpdate();
                }
                ImGui::SameLine();
                if (kaiwaSecondaryButton(ui::label("setup.close"), ImVec2(130, 38)))
                {
                    dismiss();
                }
            }
        }
    }

    if (!g_statusKey.empty())
    {
        ImGui::Spacing();
        ImGui::TextWrapped("%s", ui::tr(g_statusKey));
    }

    ImGui::SetWindowFontScale(1.0f);
    ImGui::End();
}
