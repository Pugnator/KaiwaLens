/**
 * @file tour_model.cc
 * @brief The focus tour's step machine (spec 023). See the header.
 */

#include "tour_model.hpp"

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
    case Outcome::Skipped:
        return "skipped";
    case Outcome::AutoSkipped:
        return "auto_skipped";
    case Outcome::Left:
        return "left";
    }
    return "completed";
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
    const int count = static_cast<int>(script->steps.size());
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
    if (count == 0)
    {
        state.status = ChapterStatus::Done;
        active_.reset();
    }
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
    const int index = it->second.step;
    if (index < 0 || index >= static_cast<int>(script->steps.size()))
    {
        return nullptr;
    }
    return &script->steps[static_cast<std::size_t>(index)];
}

int Model::stepIndex() const
{
    if (!active_)
    {
        return -1;
    }
    const auto it = states_.find(*active_);
    return it == states_.end() ? -1 : it->second.step;
}

int Model::stepCount() const
{
    if (!active_)
    {
        return 0;
    }
    const Chapter *script = chapter(*active_);
    return script == nullptr ? 0 : static_cast<int>(script->steps.size());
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
}

bool Model::event(Event event, std::string_view detail, Clock::time_point now)
{
    const Step *step = current();
    if (step == nullptr || !step->completes || *step->completes != event)
    {
        return false;
    }
    if (event == Event::SettingChanged && !step->settingKey.empty() && step->settingKey != detail)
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
    record(Outcome::Completed, {}, now);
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
        int step = 0;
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
    std::tm utc{};
#ifdef _WIN32
    gmtime_s(&utc, &seconds);
#else
    gmtime_r(&seconds, &utc);
#endif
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
    return std::format("{:04}-{:02}-{:02}T{:02}:{:02}:{:02}Z\t{}\t{}\t{}\t{:.1f}\t{}", utc.tm_year + 1900,
                       utc.tm_mon + 1, utc.tm_mday, utc.tm_hour, utc.tm_min, utc.tm_sec, record.chapter, record.step,
                       outcomeName(record.outcome), record.seconds, reason);
}

} // namespace Tour
