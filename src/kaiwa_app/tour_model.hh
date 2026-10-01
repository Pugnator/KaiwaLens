/**
 * @file tour_model.hh
 * @brief The focus tour's step machine (spec 023). Pure: no window, no
 *        settings, no clock of its own.
 *
 * Everything the tour decides about WHERE it is lives here: which step is
 * current, what completes it, what happened at each one. The layer that
 * draws it (focus_layer) and the controller that feeds it (focus_tour) are
 * built on top and decide nothing of this.
 *
 * Time is passed in, never read, so the record's seconds are testable; the
 * persisted state is plain strings, so a settings file can hold it without
 * this module knowing what a settings file is.
 */

#pragma once

#include <chrono>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace Tour
{

using Clock = std::chrono::system_clock;

/// The chapters, in the order the chapter list shows them.
enum class ChapterId
{
    Reading,
    Card,
    Watch,
    Everything,
};

/// The persisted name: `tour.<key>` in the settings file, and the record's
/// chapter column.
const char *chapterKey(ChapterId chapter);

/**
 * @brief What the tour can wait for.
 *
 * The first group is spec 023's: real actions, reported from the code path
 * where each happens. It goes with the live tour (spec 031 T041).
 *
 * The second is spec 031's: actions on the pretend screen, raised alike by
 * a step's demonstration and by the learner (data-model.md). The detail an
 * event carries - which shortcut, which word, what was typed - is matched
 * against the step's `settingKey` when the step names one.
 */
enum class Event
{
    CaptureStarted,
    WatchStarted,
    WordsRecognised,
    WordLookedUp,
    CardShown,
    PitchDiagramShown,
    KanjiPageOpened,
    ExamplesPageOpened,
    HearItPressed,
    StripShown,
    DictionarySearched,
    SettingChanged,
    TrayMenuOpened,
    PracticeOpened,

    /// detail: "capture" or "watch".
    ShortcutPressed,
    BoxOverText,
    BoxMissedText,
    /// detail: the mock word's id.
    WordPointed,
    /// detail: the mock word's id.
    CardOpened,
    PitchPointed,
    StrokesPointed,
    PretendKanjiPageOpened,
    PretendExamplesOpened,
    HearItClicked,
    SubtitleBoxDrawn,
    SubtitleAdvanced,
    TrayIconClicked,
    /// detail: the text typed.
    SearchTyped,
    SettingsOpened,
    SettingsThemeSwitched,
};

/// Why a step can be skipped without the learner asking (FR-010): the
/// element it would light cannot exist for this word.
enum class AutoSkip
{
    None,
    NoKanji,
    NoAccent,
    NoExamples,
};

struct Step
{
    /// `chapter.name`. Stable: the record and the saved progress store it.
    std::string id;
    /// title, caption and waiting are phrase keys (spec 024): the words are
    /// looked up in the learner's language when the step is shown.
    std::string title;
    /// Its phrase may contain `{key:hotkeys.capture}`, replaced when shown (FR-007).
    std::string caption;
    /// Anchor board name to light; empty for a caption-only step.
    std::string anchor;
    /// Shown instead of `caption` while the anchor is absent.
    std::string waiting;
    /// The event that completes the step. Unset: a show-only step,
    /// completed by pressing Next (FR-006's exceptions).
    std::optional<Event> completes;
    /// The detail the completing event must carry: for SettingChanged the
    /// setting's key, for ShortcutPressed "capture" or "watch", for
    /// WordPointed a word id. Empty means any.
    std::string settingKey;
    /// Spec 031: the id of the demonstration played when the step is shown,
    /// and the pretend screen it starts from (`page`, `video`, `desktop`,
    /// with what it assumes: `page.card:nihon`), so a chapter can start on
    /// its own. Empty on spec 023's steps.
    std::string demo;
    std::string scene;
    /// KaiwaLens's own capture view is the focus while this step is shown,
    /// so the layer shows its caption only (research R7).
    bool capture = false;
    AutoSkip autoSkip = AutoSkip::None;
    std::string autoSkipReason;
};

struct Chapter
{
    ChapterId id = ChapterId::Reading;
    std::string title; ///< a phrase key
    /// Only the reading chapter: the tour counts as done when it is.
    bool required = false;
    std::vector<Step> steps;
};

enum class ChapterStatus
{
    NotStarted,
    InProgress,
    Done,
    Skipped,
};

struct ChapterState
{
    ChapterStatus status = ChapterStatus::NotStarted;
    /// Meaningful for InProgress: the step to resume at.
    int step = 0;

    bool operator==(const ChapterState &) const = default;
};

using ChapterStates = std::map<ChapterId, ChapterState>;

enum class Outcome
{
    /// The learner did the step's action.
    Completed,
    /// A show-only step's Next (spec 031: the record tells the two apart).
    CompletedNext,
    Skipped,
    AutoSkipped,
    Left,
};

const char *outcomeName(Outcome outcome);

/// What became of a step's demonstration before its outcome (spec 031).
enum class DemoSeen
{
    /// No demonstration: a spec 023 step, or one that has none.
    None,
    /// Played to the end at least once before the learner acted.
    Watched,
    /// The learner acted while it played (FR-008).
    Interrupted,
};

const char *demoName(DemoSeen demo);

/// One line of `tour_record.txt` (FR-022, contracts/tour-record.md).
struct StepRecord
{
    Clock::time_point at;
    std::string chapter;
    std::string step;
    Outcome outcome = Outcome::Completed;
    double seconds = 0.0;
    std::string reason;
    DemoSeen demo = DemoSeen::None;
    /// How many times Show again was pressed on the step.
    int replays = 0;
};

/**
 * @brief The whole state of a tour, and the only operations on it.
 *
 * Operations while no chapter is active do nothing and return false, so a
 * caller never has to check first.
 */
class Model
{
  public:
    Model(std::vector<Chapter> script, ChapterStates states);

    /// Start @p chapter: resumes at its saved step when it is in
    /// progress, from the first step otherwise - including a finished
    /// chapter, which is how a replay begins (US5).
    void start(ChapterId chapter, Clock::time_point now);

    /// An action happened. Advances when it completes the current step.
    /// @return true when it did.
    bool event(Event event, std::string_view detail, Clock::time_point now);

    /// Next, on a show-only step. Recorded as completed.
    bool next(Clock::time_point now);
    bool skip(Clock::time_point now);
    /// Leave the tour. The chapter keeps its place, which resume reads.
    bool leave(Clock::time_point now);
    bool autoSkip(std::string reason, Clock::time_point now);

    /// The current step's demonstration played to its end. An interruption
    /// recorded earlier on the step stands: the learner did act during one.
    void demoWatched();
    /// The learner acted while the current step's demonstration played.
    void demoInterrupted();
    /// Show again, on the current step.
    void replayed();
    /// The step on screen, or null when no chapter is active.
    const Step *current() const;
    std::optional<ChapterId> active() const
    {
        return active_;
    }
    int stepIndex() const;
    int stepCount() const;
    const Chapter *chapter(ChapterId id) const;

    const ChapterStates &states() const
    {
        return states_;
    }

    /// Records produced since the last call, oldest first.
    std::vector<StepRecord> takeRecords();

  private:
    void record(Outcome outcome, std::string reason, Clock::time_point now);
    void advance(Clock::time_point now);

    std::vector<Chapter> script_;
    ChapterStates states_;
    std::optional<ChapterId> active_;
    Clock::time_point shownAt_{};
    std::vector<StepRecord> pending_;
    /// The current step's demonstration and replays, reset as a step is shown.
    DemoSeen demo_ = DemoSeen::None;
    int replays_ = 0;
};

// ── Persistence ─────────────────────────────────────────────────────────

/// `not_started`, `in_progress:N`, `done`, `skipped`.
std::string stateToString(const ChapterState &state);
/// Anything unreadable is `not_started`: a damaged value costs a replay,
/// never a tour that cannot start.
ChapterState stateFromString(std::string_view text);

/**
 * @brief Whether the reading chapter should start by itself (FR-017, FR-018).
 *
 * Only for a learner who has never started it - and never for one who
 * finished the old tour, who is offered the new one in What's New instead.
 */
bool shouldAutoStart(const ChapterStates &states, bool oldTourDone);

/// One tab-separated record line, UTC, no trailing newline: the eight
/// columns of contracts/tour-record.md.
std::string formatRecord(const StepRecord &record);

/// A record line back, as written by formatRecord or by spec 023's six
/// columns (demo `-`, replays 0). Nothing for a line that is neither.
std::optional<StepRecord> parseRecord(std::string_view line);

/// Replace every `{key:<setting>}` in @p caption with @p lookup(<setting>).
/// An unknown placeholder is left as written, so a typo shows rather than
/// vanishing.
template <typename Lookup> std::string substituteKeys(std::string_view caption, Lookup &&lookup)
{
    std::string out;
    out.reserve(caption.size());
    std::size_t at = 0;
    while (at < caption.size())
    {
        const std::size_t open = caption.find("{key:", at);
        if (open == std::string_view::npos)
        {
            out.append(caption.substr(at));
            break;
        }
        const std::size_t close = caption.find('}', open);
        if (close == std::string_view::npos)
        {
            out.append(caption.substr(at));
            break;
        }
        out.append(caption.substr(at, open - at));
        const std::string key(caption.substr(open + 5, close - open - 5));
        const std::string value = lookup(key);
        out.append(value.empty() ? std::string(caption.substr(open, close - open + 1)) : value);
        at = close + 1;
    }
    return out;
}

} // namespace Tour
