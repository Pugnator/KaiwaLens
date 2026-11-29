#pragma once
#include <cstdint>
#include <utility>
#include <vector>
#include <string>
#include <shared_mutex>
#include <atomic>
#include <nlohmann/json.hpp>
#include "ocr/ocr_engine.hh"
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

//__declspec(dllimport) int call_ocr();

extern bool selection_started;
extern double initial_x;
extern double initial_y;
extern double current_x;
extern double current_y;

enum class KaiwaMode
{
    Idle,
    OCR,
    OCR_result,
    Lookup,
    Dictionary,
    Settings,
    GrammarAnalysis,
    AnkiDeckBrowser,
    WatchSelect, ///< Selecting the region for watch mode (rubber-band UI).
    Watch,       ///< Watch mode armed: region is re-captured and re-OCR'd on change.
    FirstRun,    ///< No corpus yet: licence acceptance + dictionary download (#311).
    Welcome,     ///< The tour on a new install, or what changed after an update.
    Menu,        ///< The tray menu as a window: no tray on this desktop, or --menu (spec 026 T064).
    Tour         ///< The tour on its pretend screen (spec 031).
};

extern std::atomic<KaiwaMode> kaiwaCurrentMode;

/// Mode ESC returns to when leaving Lookup: OCR_result normally, Watch when the
/// word info was opened from a watch-mode popup (so watching resumes).
extern std::atomic<KaiwaMode> kaiwaLookupReturnMode;

/// Watch is on: set when its region is chosen, cleared only by the Watch
/// hotkey (owner, 2026-10-13: "Watch mode should not be disablable other than
/// pressing its hotkey again"). While it is set the main loop turns every
/// return to Idle - Escape, a closed popup, card, Settings or dictionary -
/// back into Watch.
extern std::atomic<bool> kaiwaWatchOn;
/// The capture overlay is open to pick one word for the screen text mode
/// (spec 067 D6): where the desktop does not say where the pointer is, a click
/// is the lookup point instead of a selection.
extern std::atomic<bool> kaiwaPickWord;

/// The word card about to open is shown without taking the keyboard (spec 068
/// FR-021): one opened by resting the pointer, which closes again once the
/// pointer leaves it unless the learner clicks into it. Read when the card's
/// window is shown.
extern std::atomic<bool> kaiwaCardWithoutFocus;

/// Hear's independent session flag (spec 066). Watch and Hear may run at the
/// same time; each mode's hotkey toggles only its own flag.
extern std::atomic<bool> kaiwaHearSession;
/// The active rubber-band selection belongs to Hear when true, otherwise to
/// Watch. This is separate from the session flags so a second mode can be
/// selected without cancelling the first.
extern std::atomic<bool> kaiwaHearSelecting;

/// Idle back to Watch while kaiwaWatchOn (watch_window.cc). The frame loops
/// call it before they act on Idle: at the top of a frame, and before the
/// Idle clean-up that would take down the strip and its popups.
void holdWatch();

#define HOTKEY_CAPTURE_SCREEN 1
#define HOTKEY_DICTIONARY 3
#define HOTKEY_GRAMMAR 4
#define HOTKEY_WATCH 5
#define HOTKEY_DISMISS 6
#define HOTKEY_WATCH_SCREENSHOT 7
#define HOTKEY_WATCH_TUNING 8
#define HOTKEY_HEAR 9
#define HOTKEY_SCREEN_TEXT 10
#define HOTKEY_SCREEN_TEXT_LOOKUP 11 ///< one lookup at the pointer, where a held key cannot be read (spec 067 D6)
#define HOTKEY_SCREEN_TEXT_LENS 12   ///< Lens Mode shown or hidden, where a held key cannot be read (spec 068 R3)

extern std::atomic<bool> isAppRunning;
extern GLFWwindow *overlayWindow;

void getGlobalMousePosX(GLFWwindow *window, double *x, double *y);

/// Return the GLFW monitor that currently contains the mouse cursor.
/// Falls back to the primary monitor if detection fails.
GLFWmonitor *getMonitorAtCursor();

/// Where the capture overlay goes (desktop coordinates): the monitor under
/// the pointer, or on a Wayland session every monitor at once, since the
/// pointer's monitor is unknown there until it is over one of our windows
/// (spec 026 US4).
struct OverlayBounds
{
    int32_t x = 0;
    int32_t y = 0;
    int32_t width = 0;
    int32_t height = 0;
};
OverlayBounds overlayBounds();

/// Centre a window of the given size on the monitor under the cursor.
void centerWindowOnCursorMonitor(GLFWwindow *window, int32_t winW, int32_t winH);

GLFWwindow *captureOverlayInit();

void drawKaiwa_wordInfoWindow();
/// Ask for the learner's word list in the background, once: the card's
/// first frame used to open the user database for it. UI thread.
void primeWordInfoWindow();
void drawKaiwa_dictionaryWindow();
void drawKaiwa_settingsWindow();
void drawKaiwa_grammarWindow();
void drawKaiwa_ankiDeckWindow();
void drawKaiwa_appUpdatePrompt();
/// Whether this copy updates itself. Only the Windows installer does: the
/// manifest names a Windows installer. The macOS developer build is built
/// again from the source (spec 028 FR-015), and a Linux package is updated
/// by installing its new package, never by the program replacing itself
/// (spec 026; sweep 2026-09-30, F02). Where false, no check runs and the
/// tray says where a new version comes from.
bool appUpdatesOffered();
void startBackgroundUpdateCheck();
void triggerManualUpdateCheck();
/// True once when the last update did not finish (spec 017 T016): the tray
/// says so, from the thread that owns it.
bool takeFailedInstallNote();
/// Start the verified installer and ask the app to exit. False when the
/// process could not be created; the prompt then shows the reason and
/// keeps the verified file for another attempt.
bool launchUpdaterAndExit();
/// Cancel any download and join the updater's workers. Call before GLFW is
/// torn down: the workers post to its event loop, and a joinable thread
/// left for static destruction is std::terminate.
void shutdownAppUpdater();
/// True while the update prompt, the dictionaries prompt or a notice is on
/// screen, so the render loop's Idle handling leaves the overlay visible.
bool appUpdateUiActive();
/// The dictionaries prompt (spec 038): the installed corpus is one this
/// version cannot use, or newer dictionaries are published, said in a
/// window of its own with the download. Sets a flag only, so any thread may
/// call it; the render loop draws it in Idle or Settings, after the update
/// prompt when both are due.
void showDictionariesPrompt();

/// Hear's first use found no speech model (spec 066): the popup that asks to
/// download it, shows the download and, when the model is whole, starts Hear.
/// A flag only, like showDictionariesPrompt: any thread may ask.
void showSpeechModelPrompt();

/// Begin Hear's area selection, as its hotkey does once everything it needs
/// is there (hotkeys.cc): the download popup calls it when the model arrived.
void startHearSelection();
/// A staged corpus went in at this start: a brief notice says so. Sets a
/// flag only.
void noteDictionariesInstalled();

#ifdef KAIWA_UI_TESTS
/// Put the update UI into one of its three states without a network call.
///
/// Only compiled for the UI-test host. Those three messages are reachable
/// in production only when a real manifest says so, which is precisely why
/// a crash in all three of them shipped unnoticed: the update check pointed
/// at a URL that 404'd for as long as the code existed.
enum class AppUpdateTestState
{
    None,
    UpdateAvailable,
    UpdateDownloading, ///< the prompt, its installer 40% downloaded
    UpdateReady,       ///< the prompt, its installer downloaded and verified
    UpToDate,
    CheckFailed,
    AdminRequired ///< the prompt, for an all-users install this account cannot update (spec 027 T028)
};
void appUpdateSetStateForTests(AppUpdateTestState state, const char *version);
void appUpdateOperationForTests(bool enabled, bool installerSucceeds);
void appUpdateCompleteDownloadForTests(bool success, bool stale = false);
int32_t appUpdateInstallerLaunchesForTests();
#endif
/* ── Getting a corpus: two ways, one of them the default ──────────────
 *
 * Downloading the ready-made corpus is what a fresh install does. Building
 * it from the original sources is the older mechanism: ~800 MB of archives
 * from six sites, then a long parse, ending at the same 871 MB database.
 * It is still here, and still correct, because it is the only way to get a
 * corpus newer than the published one - JMdict changes daily - and the only
 * way to get one at all if kaiwalens.org is unreachable. It is simply no
 * longer what a first run does by itself.
 */

/// Start downloading the published corpus on a worker thread (277 MB).
/// False when one is already running.
bool startPublishedCorpusFetch();
void requestPublishedCorpusCancel();

/// Cancel a download in flight and join the worker (exit).
///
/// Not optional. The thread stays joinable after it finishes, so leaving it
/// to static teardown is std::terminate whether or not a download is still
/// running - the same hazard shutdownAppUpdater exists for.
void shutdownPublishedCorpusFetch();

struct PublishedCorpusView
{
    bool running = false;
    bool cancelRequested = false;
    bool hasResult = false;
    bool success = false;
    /// -1 while the size is unknown (the manifest read, the unpack, the
    /// install): those steps have no total to divide by, and a progress bar
    /// that sits at 0 says something false about what is happening.
    int32_t percent = -1;
    /// "downloading", "verifying", "unpacking", "staging", "ready".
    std::string stage;
    std::string error;
    /// Downloaded and verified, waiting beside the corpus: it is put in
    /// place at the next start (DictManagement::CorpusInstall), which comes
    /// at once - KaiwaLens restarts for it (installDownloadedDictionaries).
    /// True whenever `success` is, today - kept separate so the screens say
    /// "installing" because the fetch said so, not because they assume it.
    bool restartNeeded = false;
    /// The restart that installs it could not start a new KaiwaLens: the
    /// screens say so, and the learner exits and opens it again.
    bool restartFailed = false;
};

PublishedCorpusView getPublishedCorpusView();

/// Whether kaiwalens.org publishes a newer corpus than the one installed
/// (2026-10-02), and whether this version can use the installed one at all
/// (spec 038). Asked once per run, on a worker, by startCorpusOfferCheck;
/// until it answers, and when kaiwalens.org cannot, there is no offer.
struct CorpusOfferView
{
    bool checked = false;
    bool newer = false;
    std::string installed; ///< "20260925", or empty when it was never recorded
    std::string published; ///< "20261002"
    std::uint64_t downloadBytes = 0;
    /// Why this version cannot use the installed corpus (one from before the
    /// engine tables), or empty when it can. Read from the corpus itself, so
    /// it is known whether or not kaiwalens.org answers.
    std::string required;
};

void startCorpusOfferCheck();
CorpusOfferView getCorpusOfferView();
/// True once per run when the check found a newer corpus, or one the
/// installed corpus must be replaced by: the dictionaries prompt says so,
/// and Settings offers the download too.
bool takeCorpusOfferNote();
#ifdef KAIWA_UI_TESTS
/// The check's answer, set by the interface tests instead of asked of
/// kaiwalens.org; the tray is not told.
void setCorpusOfferForTests(const CorpusOfferView &view);
/// The download's state, set by the interface tests instead of a real
/// download: Settings and the dictionaries prompt draw it as they would.
void setPublishedCorpusForTests(const PublishedCorpusView &view);
/// Put the dictionaries prompt away, whatever it shows.
void hideDictionariesPromptForTests();
/// The speech model prompt as the first press of Hear's hotkey shows it,
/// asking, with a download size to show; and putting it away.
void showSpeechModelPromptForTests(int64_t megabytes);
void hideSpeechModelPromptForTests();
#endif

/// Start a fresh KaiwaLens and let this one exit through the normal
/// shutdown, the same hand-off the app updater uses. The new process puts
/// a staged corpus in place before it opens anything. False when the new
/// process could not be started; this one then keeps running.
bool restartKaiwaLens();

/// Whether a downloaded corpus is to go in now (owner, 2026-10-04: "no need
/// in a separate action 'install dictionaries' - install at once"):
/// downloaded, staged, not refused a restart, and the learner in Idle, in
/// Settings or on the first-run screen - not in the middle of a capture, a
/// card or the reading strip, which it waits out.
bool dictionariesInstallDue(const PublishedCorpusView &view, KaiwaMode mode);
/// The render loop's, every frame: restarts KaiwaLens to install a
/// downloaded corpus when dictionariesInstallDue says so.
void installDownloadedDictionaries();

/// Whether the source-build mechanism is offered at all (corpus.build_from_source).
/// Off by default: it is the slow path to the same database, and a first run
/// that takes it spends an hour arriving where a download arrives in minutes.
bool corpusBuildFromSourceEnabled();

bool startDictionaryUpdate();
void requestDictionaryUpdateCancel();
bool isDictionaryUpdateRunning();

struct DictionaryUpdateView
{
    bool running;
    bool cancelRequested;
    bool hasResult;
    /// Nothing failed. NOT the same as "the corpus is complete" — a
    /// dictionary disabled in settings is skipped and still succeeds (#318).
    bool success;
    /// Every dictionary actually present: the only honest basis for telling
    /// a user the corpus is ready.
    bool complete;
    /// Turned off in settings and deliberately skipped.
    std::vector<std::string> disabled;
    /// Attempted and failed. Kept apart from `disabled`: one is a choice the
    /// user makes in Settings and Retry will not change, the other is an error
    /// Retry may well fix, and a failure listed as "disabled in Settings"
    /// sends the user looking in the wrong place.
    std::vector<std::string> failed;
    int32_t progress;
    /// A phrase key (spec 024): the screen looks it up when it draws. Empty: nothing to say.
    std::string messageKey;
};

DictionaryUpdateView getDictionaryUpdateView();

/// Pitch-accent columns state (#342): missing on installs whose UniDic
/// predates #341, recoverable by a forced re-import. Read by the settings
/// window every frame, so it is a cached snapshot rather than a corpus probe.
struct AccentDataView
{
    /// Accent data is missing and no re-import is running — offer the button.
    bool refetchable = false;
    bool fetching = false;
    /// A phrase key (spec 024): the screen looks it up when it draws. Empty: nothing to say.
    std::string messageKey;
};

AccentDataView getAccentDataView();

/// Start the forced UniDic re-import on a worker thread (#342). Full archive
/// download plus an 879k-row parse; never called implicitly.
bool startAccentDataRefetch();
bool drawDictionaryUpdateContent(bool showCloseButton);

/// True when the corpus holds no usable data and setup should be shown (#311).
///
/// Evaluated every frame by the render loop, so the answer is cached; see
/// invalidateCorpusStateCache for the one thing that changes it. The corpus
/// is read on a background lane (ui_tasks.hh): until that first answer,
/// and again after an invalidation, this is false - no decision yet.
bool firstRunSetupNeeded();

/// Whether the answer behind firstRunSetupNeeded is in. A decision that
/// must not be taken ahead of the setup screen (the tour's first opening)
/// waits for it. Asks for the check when it is not running.
bool corpusStateKnown();

/// Drop the cached answer behind firstRunSetupNeeded (#337).
///
/// Call after anything that can install or remove a dictionary, from any
/// thread. Cheap: the corpus is read again once, in the background.
void invalidateCorpusStateCache();

/// Whether lookups can work, for the places that must say so after the
/// setup screen was put off: a capture over an empty corpus showed kanji
/// one by one and nothing else, which reads as broken tokenizing
/// (field report, 2026-09-28).
enum class DictionaryState
{
    Ready,
    Incomplete, ///< JMdict is in; another required dictionary is not
    Missing,    ///< JMdict is not: nothing can be looked up
};

/// Cached like firstRunSetupNeeded, so it is cheap every frame. Ready while
/// the check has not answered: its callers only warn, and not on a guess.
DictionaryState dictionaryState();

/// Bring the setup screen back after "Not now", "Later" or "Close". The
/// render loop raises it from Idle as on a start.
void reopenFirstRunSetup();
void drawKaiwa_firstRunWindow();
void drawOCR_UI();
void drawOCR_Results();
void destroyOcrPopups();
bool hasOcrPopups();

/// Move the word card to the next recognised word (@p step +1) or the
/// previous one (-1), in reading order, skipping punctuation, and pin it
/// there as a click does. Space and Shift+Space. False when there is no
/// word to move to.
bool stepOcrWord(int32_t step);

/// Move the word card to the next or previous word in the current Watch/Hear
/// line (@p step +1 or -1), using the same Space and Shift+Space controls as
/// the one-shot OCR card.
bool stepWatchWord(int32_t step);

/// Consume a pending OCR result and (re)build the popups for it.
/// @param takeFocus true for a one-off capture: rebuild even when the text
///   is the same as last time. Pass false in watch mode, where results
///   refresh continuously and an unchanged line must not flicker. Nothing
///   takes focus either way - Escape is the global dismiss hotkey (#278).
void presentOcrResult(bool takeFocus);

#ifdef KAIWA_HAS_PADDLEOCR
/// A capture the screen text cache answered (spec 067): presented as a read
/// capture is, from the same place, without the recogniser.
void submitCachedCapture(Kaiwa::OCR::OCREngineResult result, double x, double y, double w, double h);

/// Once per loop: the word boxes of a capture shown while Auto Text Tracking
/// reads follow the screen under them (spec 067 FR-022): rebuilt when what
/// the cache holds there changes, taken down when none of it is left. An open
/// card stays as it is.
void followScreenTextUnderCapture();
#endif

/// Watch mode (issue #273): remember the selected screen region and reset the
/// change detector; the per-frame tick then re-captures it on an interval.
void setWatchRegion(double x, double y, double w, double h);
/// Hear (spec 066): the rectangle the subtitles go in; starts hearing.
void setHearArea(double x, double y, double w, double h);
/// Hear's text, in a window of its own, drawn every frame Hear is on - a word
/// card open as well, which takes the main window.
void drawKaiwa_hearWindow();
/// Hear's subtitles go after hear.line_seconds of silence. The keyboard
/// watcher says what the learner did meanwhile: Escape clears them at once
/// (Hear goes on), any other key or a click keeps them on screen until the
/// next words are heard (a video paused to be read).
void noteHearEscape();
/// Watch's readings: Escape hides them, Watch goes on, and they come back with
/// the next subtitle.
void noteWatchEscape();
/// Watch's readings over the subtitles have a window of their own, so a word
/// card does not have to take them away: while one is open, Watch goes on and
/// the readings stay. True when that is the case now.
bool watchReadingsStayBehindCard();
void noteHearInput();
/// What Escape does: the word card closes (to where it came from), otherwise
/// KaiwaLens goes to Idle. The overlay's key callback calls it; so does the
/// main loop for a card opened from Hear's subtitles, which the pointer opens
/// and so never has the keyboard (the video does).
void dismissWithEscape();
/// A primary-button press in desktop coordinates, for a card opened over
/// another application. Closes only a visible Lookup card clicked outside
/// its native frame; does not require the card ever to have taken focus.
bool closeWordInfoOnOutsideClick(int32_t x, int32_t y);
/// Hear ended: take its window down.
void releaseHear();
/// Stop Hear while leaving an independently running Watch session intact.
void stopHearOnly();
void shutdownHear();
/// How opaque the word card is: Hear makes it see-through so the text and the
/// video behind it can be read (hear.card_opacity); 1 otherwise.
float hearCardOpacity();
/// The sample line at the chosen size inside the rectangle being dragged
/// (window coordinates), and a note when it does not fit.
void drawHearSelectionPreview(float x, float y, float w, float h);
void drawKaiwa_watchWindow();

/// The session locked (@p locked) or unlocked (spec 032 T020, FR-008): Watch
/// stops capturing while the screen is locked and, on unlock, captures at
/// once. The same on every system; logged.
void onSessionLock(bool locked);

/// Whether Watch is held by a locked session.
bool watchPausedForLock();

#ifdef KAIWA_UI_TESTS
namespace KaiwaUI::Card
{
struct State;
struct ConjugationRow;
} // namespace KaiwaUI::Card
struct ExampleToken;
struct ExampleSentence; // namespace KaiwaUI::Card
/// The word card's state between frames (word_info_window.cc), for the
/// interface tests: stroke playback (spec 032 T041).
const KaiwaUI::Card::State &cardStateForTests();
/// The card's word's class by JMdict and by UniDic, both empty unless they
/// disagree (spec 032 T050).
std::pair<std::string, std::string> cardPartsOfSpeechForTests();
/// The card's word's conjugation table as the card was given it (T055).
const std::vector<KaiwaUI::Card::ConjugationRow> &cardConjugationForTests();
/// The example words with their marks, as the card last drew them (T060).
const std::vector<ExampleToken> &cardExampleMarksForTests();
/// The examples as the card last drew them, in the order it drew them (T061).
const std::vector<ExampleSentence> &cardExamplesForTests();
#endif

/// True once after an unlock: Watch should capture at once (watch_lock.cc).
bool takeWatchLookNow();

/// Give the overlay back after Watch ends (spec 022, T017).
///
/// The reading strip resizes the shared overlay window down to one line and
/// lowers its size floor to get there. Every other surface in this shell
/// expects a monitor-sized viewport, so the way out has to put it back —
/// and it has to be callable from the idle path, because Watch's own draw
/// stops being called the moment the mode changes. Does nothing when the
/// strip never took the window.
void releaseWatchStrip();
void hideWatchReadingOverlay();
void requestWatchScreenshot();
void finishWatchScreenshot();

/// @p text as the OCR popups show it: Segmenter::words joined with spaces.
/// Dictionary-backed and therefore too slow for the render thread — call it
/// from the OCR worker (see OCRManager::setResultPostProcessor).
std::string tokenizeForDisplay(const std::string &text);
/// The grammar constructions in @p text, for its popup's underlines (#271).
/// Lua: from the OCR worker, beside tokenizeForDisplay.
std::vector<Kaiwa::OCR::OCRConstruction> constructionsForDisplay(const std::string &text);
/// Start listening for the hotkeys in settings, logging each one
/// registered (spec 026 T014: the listening is the platform's).
void startHotkeys();
/// Do what hotkey @p id is for: the platform's HotkeyPressed, on the main thread.
void onHotkeyPressed(int32_t id);
/// Stop listening and release every key.
void stopHotkeyListener();
/// Active combinations as {combo, phrase key of what it does} for display
/// in settings.
std::vector<std::pair<std::string, std::string>> activeHotkeys();

/// One shortcut as Settings lets the learner change it: the config key it is
/// stored under, what it does (a phrase key), its default and what it is now.
struct HotkeyEntry
{
    std::string settingsKey;
    std::string description;
    std::string defaultCombo;
    std::string current;
};
std::vector<HotkeyEntry> hotkeyEntries();
/// A shortcut as the settings write it ("Ctrl+Alt+X"), as this system shows
/// it: unchanged, except on a Mac, which names the keys as its keyboard does
/// ("Control+Option+X", spec 028 FR-014).
std::string shownShortcut(const std::string &settingText);
/// Move any pending registration failures into @p out, as {combo, phrase
/// key of what it does}. @return true when there were any - the main
/// thread raises a tray balloon for them (#283), worded when it is shown.
bool takeHotkeyFailures(std::vector<std::pair<std::string, std::string>> &out);
/// Show a tray notification balloon.
void showTrayBalloon(const std::string &title, const std::string &text);
/// Enable/disable a global ESC hotkey. Lets result popups be dismissed
/// without ever taking foreground focus from the video being read (#278).
void requestDismissHotkey(bool enable);
/// The same global ESC for a word card, held while the card is up: a card
/// opened from Hear's or Watch's text sits over a full-screen video, which has
/// the keyboard, so the card's own window never hears the key.
void requestCardDismissHotkey(bool enable);

/// Capture status toast (#278): shown from submit until popups appear, and
/// used to surface failures that would otherwise be silent.
void noteCaptureSubmitted(double x, double y, bool engineReady);
/// The screen could not be read at all (spec 026 FR-007): @p refused when
/// the learner or the desktop said no, else @p reason in the system's words.
void showCaptureFailed(double x, double y, bool refused, const std::string &reason);
/// Whether the screen may be read now. On macOS, when Screen Recording is
/// missing: the first time KaiwaLens explains and asks, later it says where
/// to turn it on; either way false, and no capture starts (spec 028 T033).
/// Always true on the other systems.
bool ensureScreenPermission();
void updateCaptureStatus();
void hideCaptureStatus();
