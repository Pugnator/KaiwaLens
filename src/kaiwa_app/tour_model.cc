/**
 * @file tour_model.cc
 * @brief The focus tour's step machine (spec 023). See the header.
 */

#include "kaiwa/platform/locale.hh"
#include "tour_model.hh"

#include <cstdint>
#include <charconv>
#include <ctime>
#include <format>

namespace Tour
{

const char *chapterKey(ChapterId chapter)
{
    switch (chapter)
    {
    case ChapterId::Reading:
        return "reading";
    case ChapterId::Card:
        return "card";
    case ChapterId::Watch:
        return "watch";
    case ChapterId::Everything:
        return "everything";
    }
    return "reading";
}

const char *outcomeName(Outcome outcome)
{
    switch (outcome)
    {
    case Outcome::Completed:
        return "completed";
    case Outcome::CompletedNext:
        return "completed_next";
    case Outcome::Skipped:
        return "skipped";
    case Outcome::AutoSkipped:
        return "auto_skipped";
    case Outcome::Left:
        return "left";
    }
    return "completed";
}

const char *demoName(DemoSeen demo)
{
    switch (demo)
    {
    case DemoSeen::None:
        return "-";
    case DemoSeen::Watched:
        return "watched";
    case DemoSeen::Interrupted:
        return "interrupted";
    }
    return "-";
}

Model::Model(std::vector<Chapter> script, ChapterStates states) : script_(std::move(script)), states_(std::move(states))
{
    for (const auto &chapter : script_)
    {
        states_.try_emplace(chapter.id);
    }
}

const Chapter *Model::chapter(ChapterId id) const
{
    for (const auto &chapter : script_)
    {
        if (chapter.id == id)
        {
            return &chapter;
        }
    }
    return nullptr;
}

void Model::start(ChapterId id, Clock::time_point now)
{
    const Chapter *script = chapter(id);
    if (script == nullptr)
    {
        return;
    }
    ChapterState &state = states_[id];
    const int32_t count = static_cast<int32_t>(script->steps.size());
    // Resume only a chapter that was left part-way and still has that
    // step. Anything else - never started, finished, skipped, or a saved
    // step the script no longer has - begins at the first step.
    if (state.status != ChapterStatus::InProgress || state.step < 0 || state.step >= count)
    {
        state.step = 0;
    }
    state.status = ChapterStatus::InProgress;
    active_ = id;
    shownAt_ = now;
    demo_ = DemoSeen::None;
    replays_ = 0;
    if (count == 0)
    {
        state.status = ChapterStatus::Done;
        active_.reset();
    }
}

void Model::startOver(Clock::time_point now)
{
    if (!active_)
    {
        return;
    }
    const ChapterId id = *active_;
    states_[id] = ChapterState{};
    start(id, now);
}

const Step *Model::current() const
{
    if (!active_)
    {
        return nullptr;
    }
    const Chapter *script = chapter(*active_);
    const auto it = states_.find(*active_);
    if (script == nullptr || it == states_.end())
    {
        return nullptr;
    }
    const int32_t index = it->second.step;
    if (index < 0 || index >= static_cast<int32_t>(script->steps.size()))
    {
        return nullptr;
    }
    return &script->steps[static_cast<std::size_t>(index)];
}

int32_t Model::stepIndex() const
{
    if (!active_)
    {
        return -1;
    }
    const auto it = states_.find(*active_);
    return it == states_.end() ? -1 : it->second.step;
}

int32_t Model::stepCount() const
{
    if (!active_)
    {
        return 0;
    }
    const Chapter *script = chapter(*active_);
    return script == nullptr ? 0 : static_cast<int32_t>(script->steps.size());
}

void Model::record(Outcome outcome, std::string reason, Clock::time_point now)
{
    const Step *step = current();
    if (step == nullptr || !active_)
    {
        return;
    }
    StepRecord entry;
    entry.at = now;
    entry.chapter = chapterKey(*active_);
    entry.step = step->id;
    entry.outcome = outcome;
    entry.seconds = std::chrono::duration<double>(now - shownAt_).count();
    if (entry.seconds < 0.0)
    {
        entry.seconds = 0.0; // a clock that stepped backwards is not a negative wait
    }
    entry.reason = std::move(reason);
    entry.demo = demo_;
    entry.replays = replays_;
    pending_.push_back(std::move(entry));
}

void Model::advance(Clock::time_point now)
{
    if (!active_)
    {
        return;
    }
    ChapterState &state = states_[*active_];
    ++state.step;
    if (state.step >= stepCount())
    {
        state.status = ChapterStatus::Done;
        state.step = 0;
        active_.reset();
        return;
    }
    shownAt_ = now;
    demo_ = DemoSeen::None;
    replays_ = 0;
}

bool Model::event(Event event, std::string_view detail, Clock::time_point now)
{
    const Step *step = current();
    if (step == nullptr || !step->completes || *step->completes != event)
    {
        return false;
    }
    // The detail the step names, for any event: the setting's key, which
    // shortcut, which word (spec 031: capture's step is not Watch's).
    if (!step->settingKey.empty() && step->settingKey != detail)
    {
        return false;
    }
    record(Outcome::Completed, {}, now);
    advance(now);
    return true;
}

bool Model::next(Clock::time_point now)
{
    const Step *step = current();
    // Next completes only a step that has nothing to do. A step that waits
    // for a real action is moved past with Skip, and the record says so.
    if (step == nullptr || step->completes)
    {
        return false;
    }
    record(Outcome::CompletedNext, {}, now);
    advance(now);
    return true;
}

bool Model::skip(Clock::time_point now)
{
    if (current() == nullptr)
    {
        return false;
    }
    record(Outcome::Skipped, {}, now);
    advance(now);
    return true;
}

bool Model::leave(Clock::time_point now)
{
    if (current() == nullptr)
    {
        return false;
    }
    record(Outcome::Left, {}, now);
    // The chapter stays in progress at this step: that is what resume reads.
    active_.reset();
    return true;
}

bool Model::autoSkip(std::string reason, Clock::time_point now)
{
    if (current() == nullptr)
    {
        return false;
    }
    record(Outcome::AutoSkipped, std::move(reason), now);
    advance(now);
    return true;
}

void Model::demoWatched()
{
    if (current() != nullptr && demo_ == DemoSeen::None)
    {
        demo_ = DemoSeen::Watched;
    }
}

void Model::demoInterrupted()
{
    if (current() != nullptr)
    {
        demo_ = DemoSeen::Interrupted;
    }
}

void Model::replayed()
{
    if (current() != nullptr)
    {
        ++replays_;
    }
}

std::vector<StepRecord> Model::takeRecords()
{
    std::vector<StepRecord> out;
    out.swap(pending_);
    return out;
}

std::string stateToString(const ChapterState &state)
{
    switch (state.status)
    {
    case ChapterStatus::NotStarted:
        return "not_started";
    case ChapterStatus::InProgress:
        return std::format("in_progress:{}", state.step);
    case ChapterStatus::Done:
        return "done";
    case ChapterStatus::Skipped:
        return "skipped";
    }
    return "not_started";
}

ChapterState stateFromString(std::string_view text)
{
    ChapterState state;
    if (text == "done")
    {
        state.status = ChapterStatus::Done;
    }
    else if (text == "skipped")
    {
        state.status = ChapterStatus::Skipped;
    }
    else if (text.starts_with("in_progress:"))
    {
        const std::string_view number = text.substr(12);
        int32_t step = 0;
        const auto [ptr, err] = std::from_chars(number.data(), number.data() + number.size(), step);
        if (err == std::errc() && ptr == number.data() + number.size() && step >= 0)
        {
            state.status = ChapterStatus::InProgress;
            state.step = step;
        }
    }
    return state;
}

bool shouldAutoStart(const ChapterStates &states, bool oldTourDone)
{
    if (oldTourDone)
    {
        return false;
    }
    const auto it = states.find(ChapterId::Reading);
    return it == states.end() || it->second.status == ChapterStatus::NotStarted;
}

std::string formatRecord(const StepRecord &record)
{
    const std::time_t seconds = Clock::to_time_t(record.at);
    const std::tm utc = Kaiwa::Platform::Locale::utcTime(seconds);
    // A reason is prose and may carry what the record cannot: a tab would
    // split a column, a newline a record.
    std::string reason = record.reason;
    for (char &c : reason)
    {
        if (c == '\t' || c == '\n' || c == '\r')
        {
            c = ' ';
        }
    }
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z\t{}\t{}\t{}\t{:.1f}\t{}\t{}\t{}", utc.tm_year + 1900,
                       utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec, record.chapter, record.step,
                       outcomeName(record.outcome), record.seconds, reason, demoName(record.demo), record.replays);
}

namespace
{
std::vector<std::string_view> splitTabs(std::string_view line)
{
    std::vector<std::string_view> columns;
    std::size_t from = 0;
    while (true)
    {
        const std::size_t tab = line.find('\t', from);
        columns.push_back(line.substr(from, tab == std::string_view::npos ? std::string_view::npos : tab - from));
        if (tab == std::string_view::npos)
        {
            return columns;
        }
        from = tab + 1;
    }
}

template <typename Number> bool readNumber(std::string_view text, Number &out)
{
    const auto [ptr, err] = std::from_chars(text.data(), text.data() + text.size(), out);
    return err == std::errc() && ptr == text.data() + text.size();
}

/// "13.9", as formatRecord writes it. Not std::from_chars for double: the
/// Mac's libc++ gained it late, and the column has one decimal.
bool readSeconds(std::string_view text, double &out)
{
    const std::size_t dot = text.find('.');
    int64_t whole = 0;
    if (!readNumber(text.substr(0, dot), whole) || whole < 0)
    {
        return false;
    }
    double fraction = 0.0;
    if (dot != std::string_view::npos)
    {
        const std::string_view digits = text.substr(dot + 1);
        int64_t tenths = 0;
        if (digits.empty() || !readNumber(digits, tenths) || tenths < 0)
        {
            return false;
        }
        fraction = static_cast<double>(tenths);
        for (std::size_t i = 0; i < digits.size(); ++i)
        {
            fraction /= 10.0;
        }
    }
    out = static_cast<double>(whole) + fraction;
    return true;
}

/// 2026-09-30T12:01:05Z, as formatRecord writes it.
std::optional<Clock::time_point> readUtc(std::string_view text)
{
    int32_t year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
    if (text.size() != 20 || text[4] != '-' || text[7] != '-' || text[10] != 'T' || text[13] != ':' ||
        text[16] != ':' || text[19] != 'Z' || !readNumber(text.substr(0, 4), year) ||
        !readNumber(text.substr(5, 2), month) || !readNumber(text.substr(8, 2), day) ||
        !readNumber(text.substr(11, 2), hour) || !readNumber(text.substr(14, 2), minute) ||
        !readNumber(text.substr(17, 2), second))
    {
        return std::nullopt;
    }
    const std::chrono::year_month_day date{std::chrono::year{year}, std::chrono::month{static_cast<uint32_t>(month)},
                                           std::chrono::day{static_cast<uint32_t>(day)}};
    if (!date.ok())
    {
        return std::nullopt;
    }
    return std::chrono::sys_days{date} + std::chrono::hours{hour} + std::chrono::minutes{minute} +
           std::chrono::seconds{second};
}
} // namespace

std::optional<StepRecord> parseRecord(std::string_view line)
{
    const auto columns = splitTabs(line);
    if (columns.size() != 6 && columns.size() != 8)
    {
        return std::nullopt;
    }
    StepRecord record;
    const auto when = readUtc(columns[0]);
    if (!when)
    {
        return std::nullopt;
    }
    record.at = *when;
    record.chapter = std::string(columns[1]);
    record.step = std::string(columns[2]);
    bool known = false;
    for (const Outcome outcome :
         {Outcome::Completed, Outcome::CompletedNext, Outcome::Skipped, Outcome::AutoSkipped, Outcome::Left})
    {
        if (columns[3] == outcomeName(outcome))
        {
            record.outcome = outcome;
            known = true;
        }
    }
    if (!known || !readSeconds(columns[4], record.seconds))
    {
        return std::nullopt;
    }
    record.reason = std::string(columns[5]);
    if (columns.size() == 8)
    {
        if (columns[6] == demoName(DemoSeen::Watched))
        {
            record.demo = DemoSeen::Watched;
        }
        else if (columns[6] == demoName(DemoSeen::Interrupted))
        {
            record.demo = DemoSeen::Interrupted;
        }
        else if (columns[6] != demoName(DemoSeen::None))
        {
            return std::nullopt;
        }
        if (!readNumber(columns[7], record.replays) || record.replays < 0)
        {
            return std::nullopt;
        }
    }
    return record;
}

} // namespace Tour
