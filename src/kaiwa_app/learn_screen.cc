/// @file learn_screen.cc
/// @brief The daily run drawn: offer, encounter, reveal, second look, summary.

#include "learn_screen.hpp"

#include "imgui.h"

#include "dict_search.hpp"
#include "logger/log.hpp"
#include "nihongo/learn_run.hpp"
#include "settings/manager.hpp"

#include <algorithm>
#include <atomic>
#include <cstring>
#include <filesystem>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace KaiwaUI::Learn
{

namespace
{

using Kotoba::Learn::Card;
using Kotoba::Learn::Cluster;
using Kotoba::Learn::Day;

// The board's own colours - the game window hands ImGui its untouched
// style back before drawing, so these are the game's roles, matching
// kotoba_battle_window.cc's named set.
constexpr ImVec4 kRight{0.42f, 0.85f, 0.39f, 1.0f};
constexpr ImVec4 kWrong{1.0f, 0.4f, 0.4f, 1.0f};
constexpr ImVec4 kNew{1.0f, 0.85f, 0.35f, 1.0f};
constexpr ImVec4 kHeld{0.55f, 0.75f, 1.0f, 1.0f};

constexpr int kCountMin = 10;
constexpr int kCountMax = 40;
constexpr int kCountDefault = 30;
constexpr std::size_t kOffered = 3;
/// Text size as a percentage of the game's own. Sentences are the thing
/// being read here, and the board's size was chosen for buttons.
constexpr int kTextMin = 100;
constexpr int kTextMax = 200;
constexpr int kTextDefault = 100;
constexpr const char *kKeyText = "learn.text_percent";
constexpr const char *kKeyLevel = "learn.level";
constexpr const char *kKeyCount = "learn.count";

/// What a guess came to. Kept per card so the summary can count them.
enum class Verdict
{
    None,
    Right,
    Wrong,
    Blank
};

/// The day's position. Touched by the UI thread only, except `day` and
/// `err`, which the worker fills once and hands over under `mutex`.
struct Run
{
    Phase phase = Phase::Start;
    int level = 5;
    int count = kCountDefault;
    int textPercent = kTextDefault;
    std::string progressPath;
    std::set<std::string> met;
    bool firstDay = true;

    // Dealt by the worker.
    std::mutex mutex;
    Day day;
    std::string err;
    std::atomic<bool> dealing{false};
    std::atomic<bool> dealt{false};
    std::thread worker;
    /// The worker's own connection, kept for the second look. Used from
    /// the UI thread only after the worker has been joined.
    std::unique_ptr<Search::DictSearch> search;

    // Where the day is.
    std::vector<Cluster> pending; ///< Clusters not yet taken.
    std::vector<Card> queue;      ///< Cards of the open cluster, or the loose deal, or the second look.
    std::size_t at = 0;
    std::string queueTitle;
    bool secondLook = false;
    bool looseDone = false;
    std::vector<Card> missed;
    Verdict verdict = Verdict::None;
    char guess[128] = {};
    bool focusGuess = false;

    // The day's count.
    int shown = 0;
    int right = 0;
    int wrong = 0;
    int blank = 0;
    int recovered = 0;
    int clusterRight = 0;
    int clusterShown = 0;
    std::vector<std::string> tomorrow;
};

Run &run()
{
    static Run r;
    return r;
}

/// Every text size in the run, times the learner's setting.
void scaleText(float base)
{
    ImGui::SetWindowFontScale(base * static_cast<float>(run().textPercent) / 100.0f);
}

void saveSettings(const Run &r)
{
    auto &sm = Settings::SettingsManager::get();
    sm.setInt(kKeyText, r.textPercent);
    sm.setInt(kKeyLevel, r.level);
    sm.setInt(kKeyCount, r.count);
    sm.save();
}

bool s_active = false;

std::string defaultProgressPath()
{
    return (std::filesystem::path(Settings::SettingsManager::get().getAppDir()) / "learn_progress.txt").string();
}

void joinWorker(Run &r)
{
    if (r.worker.joinable())
    {
        r.worker.join();
    }
}

std::string join(const std::vector<std::string> &v, const char *sep = ", ")
{
    std::string s;
    for (const auto &x : v)
    {
        if (!s.empty())
        {
            s += sep;
        }
        s += x;
    }
    return s;
}

void centerNext(float width)
{
    const float avail = ImGui::GetContentRegionAvail().x;
    if (avail > width)
    {
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (avail - width) * 0.5f);
    }
}

void centeredText(const std::string &text)
{
    centerNext(ImGui::CalcTextSize(text.c_str()).x);
    ImGui::TextUnformatted(text.c_str());
}

void centeredText(const std::string &text, const ImVec4 &colour)
{
    ImGui::PushStyleColor(ImGuiCol_Text, colour);
    centeredText(text);
    ImGui::PopStyleColor();
}

/// The sentence with the word lit. Falls back to plain wrapped text and a
/// separate word line when the sentence is too wide for one row, or when
/// the word is inflected past every spelling the entry has.
void drawSentence(const Card &card)
{
    if (card.sentence.empty())
    {
        centeredText(card.word, kNew);
        return;
    }
    std::size_t pos = std::string::npos;
    std::size_t len = 0;
    for (const std::string &form : card.forms.empty() ? std::vector<std::string>{card.word} : card.forms)
    {
        const std::size_t p = card.sentence.find(form);
        if (p != std::string::npos && (pos == std::string::npos || p < pos))
        {
            pos = p;
            len = form.size();
        }
    }
    const float width = ImGui::CalcTextSize(card.sentence.c_str()).x;
    if (pos == std::string::npos || width > ImGui::GetContentRegionAvail().x)
    {
        ImGui::TextWrapped("%s", card.sentence.c_str());
        centeredText(card.word, kNew);
        return;
    }
    const std::string before = card.sentence.substr(0, pos);
    const std::string word = card.sentence.substr(pos, len);
    const std::string after = card.sentence.substr(pos + len);
    centerNext(width);
    ImGui::TextUnformatted(before.c_str());
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::PushStyleColor(ImGuiCol_Text, kNew);
    ImGui::TextUnformatted(word.c_str());
    ImGui::PopStyleColor();
    ImGui::SameLine(0.0f, 0.0f);
    ImGui::TextUnformatted(after.c_str());
}

/// The parts: held ones in the held colour with what they are held from,
/// new ones plain. Nothing about this word's meaning.
void drawParts(const Card &card)
{
    for (const auto &p : card.parts)
    {
        std::string line = p.kanji + "  ";
        if (!p.held())
        {
            line += "new";
            ImGui::TextDisabled("%s", line.c_str());
            continue;
        }
        if (!p.heldIn.empty())
        {
            line += "you hold it from " + join(p.heldIn);
        }
        else
        {
            line += "held";
        }
        ImGui::PushStyleColor(ImGuiCol_Text, kHeld);
        ImGui::TextUnformatted(line.c_str());
        ImGui::PopStyleColor();
    }
}

void startDeal(Run &r)
{
    joinWorker(r);
    r.dealt.store(false, std::memory_order_release);
    r.dealing.store(true, std::memory_order_release);
    r.phase = Phase::Dealing;
    const int level = r.level;
    const int count = r.count;
    const std::set<std::string> met = r.met;
    const uint32_t seed = static_cast<uint32_t>(met.size()) + 1;
    r.worker = std::thread(
        [&r, level, count, met, seed]
        {
            Day day;
            std::string err;
            try
            {
                if (!r.search)
                {
                    r.search = std::make_unique<Search::DictSearch>();
                }
                Kotoba::Learn::dealDay(*r.search, {level}, met, count, seed, day, err);
            }
            catch (const std::exception &e)
            {
                err = e.what();
            }
            {
                std::lock_guard<std::mutex> lock(r.mutex);
                r.day = std::move(day);
                r.err = err;
            }
            r.dealt.store(true, std::memory_order_release);
            r.dealing.store(false, std::memory_order_release);
        });
}

/// Move the dealt day into the table. UI thread, after the worker is done.
void takeDeal(Run &r)
{
    joinWorker(r);
    std::lock_guard<std::mutex> lock(r.mutex);
    r.pending = std::move(r.day.clusters);
    r.day.clusters.clear();
    r.phase = r.err.empty() ? Phase::Offer : Phase::Start;
}

void showCard(Run &r)
{
    if (r.at >= r.queue.size())
    {
        return;
    }
    Kotoba::Learn::annotate(r.queue[r.at], r.met);
    r.verdict = Verdict::None;
    r.guess[0] = '\0';
    r.focusGuess = true;
    r.phase = Phase::Encounter;
}

void openQueue(Run &r, std::vector<Card> cards, std::string title)
{
    r.queue = std::move(cards);
    r.queueTitle = std::move(title);
    r.at = 0;
    r.clusterRight = 0;
    r.clusterShown = 0;
    showCard(r);
}

void finishDay(Run &r)
{
    if (!Kotoba::Learn::saveMet(r.progressPath, r.met))
    {
        LOG_INFO("Learn: could not write {}\n", r.progressPath);
    }
    // Tomorrow's anchors: one more deal, three characters of curiosity.
    r.tomorrow.clear();
    if (r.search)
    {
        Day next;
        std::string err;
        if (Kotoba::Learn::dealDay(*r.search, {r.level}, r.met, r.count, static_cast<uint32_t>(r.met.size()) + 1, next,
                                   err))
        {
            for (std::size_t i = 0; i < std::min(kOffered, next.clusters.size()); ++i)
            {
                r.tomorrow.push_back(next.clusters[i].anchor);
            }
        }
    }
    r.phase = Phase::Summary;
}

/// After a card is answered and Next pressed: the next card, the next
/// queue, or the end of the day.
void advance(Run &r)
{
    ++r.at;
    if (r.at < r.queue.size())
    {
        showCard(r);
        return;
    }
    if (!r.pending.empty())
    {
        r.phase = Phase::Offer;
        return;
    }
    if (!r.looseDone)
    {
        r.looseDone = true;
        std::vector<Card> loose;
        {
            std::lock_guard<std::mutex> lock(r.mutex);
            loose = std::move(r.day.loose);
            r.day.loose.clear();
        }
        if (!loose.empty())
        {
            openQueue(r, std::move(loose), "A few on their own");
            return;
        }
    }
    if (!r.secondLook && !r.missed.empty())
    {
        r.secondLook = true;
        std::vector<Card> again = std::move(r.missed);
        r.missed.clear();
        if (r.search)
        {
            for (auto &c : again)
            {
                Kotoba::Learn::otherSentence(*r.search, c);
            }
        }
        openQueue(r, std::move(again), "Second look, in another sentence");
        return;
    }
    finishDay(r);
}

void answer(Run &r, bool blank)
{
    Card &card = r.queue[r.at];
    Verdict v = Verdict::Blank;
    if (!blank)
    {
        v = Kotoba::Learn::guessMatches(r.guess, card.gloss) ? Verdict::Right : Verdict::Wrong;
    }
    r.verdict = v;
    if (r.secondLook)
    {
        if (v == Verdict::Right)
        {
            ++r.recovered;
        }
    }
    else
    {
        ++r.shown;
        ++r.clusterShown;
        r.met.insert(card.word);
        if (v == Verdict::Right)
        {
            ++r.right;
            ++r.clusterRight;
        }
        else
        {
            (v == Verdict::Wrong ? r.wrong : r.blank)++;
            r.missed.push_back(card);
        }
    }
    r.phase = Phase::Reveal;
}

void drawStart(Run &r)
{
    scaleText(0.55f);
    centeredText("Learn new words");
    scaleText(0.5f);
    ImGui::Spacing();
    if (r.met.empty())
    {
        // Teaching, once. Cooper: beginners do not stay beginners.
        ImGui::TextWrapped("Each cluster is a few words sharing one kanji. Pick a cluster, then guess each word's "
                           "meaning in English before it is shown. Words you miss come back once, in another "
                           "sentence, at the end.");
    }
    else
    {
        centeredText(std::to_string(r.met.size()) + " words met so far");
    }
    ImGui::Spacing();
    if (!r.err.empty())
    {
        centeredText(r.err, kWrong);
        ImGui::Spacing();
    }
    centerNext(300.0f);
    ImGui::BeginGroup();
    ImGui::TextDisabled("Level");
    ImGui::SameLine();
    ImGui::RadioButton("N5", &r.level, 5);
    ImGui::SameLine();
    ImGui::RadioButton("N4", &r.level, 4);
    ImGui::SameLine();
    ImGui::RadioButton("N3", &r.level, 3);
    ImGui::SetNextItemWidth(200.0f);
    ImGui::SliderInt("Words today", &r.count, kCountMin, kCountMax);
    ImGui::SetNextItemWidth(200.0f);
    if (ImGui::SliderInt("Text size", &r.textPercent, kTextMin, kTextMax, "%d%%"))
    {
        saveSettings(r);
    }
    ImGui::EndGroup();
    ImGui::Spacing();
    centerNext(200.0f);
    if (ImGui::Button("Start today's run", ImVec2(200, 40)))
    {
        r.err.clear();
        saveSettings(r);
        startDeal(r);
    }
    ImGui::Spacing();
    centerNext(150.0f);
    if (ImGui::Button("Menu", ImVec2(150, 35)))
    {
        close();
    }
    scaleText(1.0f);
}

void drawOffer(Run &r)
{
    scaleText(0.55f);
    centeredText(std::to_string(r.pending.size()) + (r.pending.size() == 1 ? " cluster left" : " clusters left"));
    scaleText(0.5f);
    ImGui::Spacing();
    const std::size_t offered = std::min(kOffered, r.pending.size());
    std::size_t taken = offered; // none
    for (std::size_t i = 0; i < offered; ++i)
    {
        const Cluster &c = r.pending[i];
        ImGui::PushID(static_cast<int>(i));
        ImGui::BeginGroup();
        scaleText(1.0f);
        ImGui::PushStyleColor(ImGuiCol_Text, kNew);
        ImGui::TextUnformatted(c.anchor.c_str());
        ImGui::PopStyleColor();
        ImGui::SameLine(0.0f, 24.0f);
        scaleText(0.5f);
        ImGui::BeginGroup();
        ImGui::TextUnformatted(join(c.anchorMeanings).c_str());
        std::string where = std::to_string(c.cards.size()) + " words";
        if (c.lesson > 0)
        {
            where += "   " + c.textbook + " textbook, lesson " + std::to_string(c.lesson);
        }
        ImGui::TextDisabled("%s", where.c_str());
        ImGui::EndGroup();
        ImGui::SameLine(0.0f, 24.0f);
        if (ImGui::Button("Take", ImVec2(90, 40)))
        {
            taken = i;
        }
        ImGui::EndGroup();
        ImGui::PopID();
        ImGui::Spacing();
    }
    if (taken < offered)
    {
        Cluster c = std::move(r.pending[taken]);
        r.pending.erase(r.pending.begin() + static_cast<std::ptrdiff_t>(taken));
        openQueue(r, std::move(c.cards), c.anchor + "  " + join(c.anchorMeanings));
    }
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();
    centerNext(150.0f);
    if (ImGui::Button("Menu", ImVec2(150, 35)))
    {
        close();
    }
    scaleText(1.0f);
}

void drawCard(Run &r)
{
    const Card &card = r.queue[r.at];
    scaleText(0.5f);
    const std::string head = r.queueTitle + "   " + std::to_string(r.at + 1) + " / " + std::to_string(r.queue.size());
    ImGui::TextDisabled("%s", head.c_str());
    ImGui::Spacing();

    scaleText(0.85f);
    drawSentence(card);
    scaleText(0.5f);
    ImGui::Spacing();
    drawParts(card);
    ImGui::Spacing();
    ImGui::Separator();
    ImGui::Spacing();

    if (r.phase == Phase::Encounter)
    {
        centeredText("Meaning?");
        centerNext(360.0f);
        if (r.focusGuess)
        {
            ImGui::SetKeyboardFocusHere();
            r.focusGuess = false;
        }
        ImGui::SetNextItemWidth(360.0f);
        if (ImGui::InputText("##guess", r.guess, sizeof(r.guess), ImGuiInputTextFlags_EnterReturnsTrue))
        {
            answer(r, r.guess[0] == '\0');
        }
        ImGui::Spacing();
        centerNext(140.0f + 16.0f + 140.0f);
        if (ImGui::Button("Reveal", ImVec2(140, 40)))
        {
            answer(r, r.guess[0] == '\0');
        }
        ImGui::SameLine(0.0f, 16.0f);
        if (ImGui::Button("No idea", ImVec2(140, 40)))
        {
            answer(r, true);
        }
    }
    else
    {
        switch (r.verdict)
        {
        case Verdict::Right:
            centeredText("Right", kRight);
            break;
        case Verdict::Wrong:
            centeredText("No", kWrong);
            break;
        default:
            break;
        }
        scaleText(0.7f);
        centeredText(card.word + "  " + card.reading, kNew);
        scaleText(0.55f);
        std::vector<std::string> shown(card.gloss.begin(),
                                       card.gloss.begin() + std::min<std::ptrdiff_t>(std::ssize(card.gloss), 3));
        centeredText(join(shown));
        if (!card.sentenceEn.empty())
        {
            ImGui::PushStyleColor(ImGuiCol_Text, ImGui::GetStyleColorVec4(ImGuiCol_TextDisabled));
            ImGui::TextWrapped("%s", card.sentenceEn.c_str());
            ImGui::PopStyleColor();
        }
        scaleText(0.5f);
        for (const auto &p : card.parts)
        {
            if (!p.held() && !p.meanings.empty())
            {
                ImGui::TextDisabled("%s", (p.kanji + " was new: " + join(p.meanings)).c_str());
            }
        }
        ImGui::Spacing();
        centerNext(140.0f);
        if (ImGui::Button("Next", ImVec2(140, 40)) || ImGui::IsKeyPressed(ImGuiKey_Enter) ||
            ImGui::IsKeyPressed(ImGuiKey_KeypadEnter))
        {
            advance(r);
        }
    }

    ImGui::Spacing();
    ImGui::Separator();
    scaleText(0.5f);
    centerNext(150.0f);
    if (ImGui::Button("Menu", ImVec2(150, 35)))
    {
        close();
    }
    scaleText(1.0f);
}

void drawSummary(Run &r)
{
    scaleText(0.55f);
    centeredText("Done for today");
    scaleText(0.5f);
    ImGui::Spacing();
    centeredText(std::to_string(r.shown) + " words met");
    centeredText(std::to_string(r.right) + " guessed before the reveal", kRight);
    if (r.wrong > 0)
    {
        centeredText(std::to_string(r.wrong) + " wrong", kWrong);
    }
    if (r.blank > 0)
    {
        centeredText(std::to_string(r.blank) + " no idea");
    }
    if (r.secondLook)
    {
        centeredText(std::to_string(r.recovered) + " came back on the second look");
    }
    ImGui::Spacing();
    if (!r.tomorrow.empty())
    {
        centeredText("Tomorrow leans on");
        scaleText(1.0f);
        centeredText(join(r.tomorrow, "   "), kNew);
        scaleText(0.5f);
    }
    ImGui::Spacing();
    centerNext(150.0f);
    if (ImGui::Button("Menu", ImVec2(150, 35)))
    {
        close();
    }
    scaleText(1.0f);
}

} // namespace

void setProgressPath(const std::string &path)
{
    run().progressPath = path;
}

void open()
{
    Run &r = run();
    joinWorker(r);
    if (r.progressPath.empty())
    {
        r.progressPath = defaultProgressPath();
    }
    {
        const auto &sm = Settings::SettingsManager::get();
        r.textPercent = std::clamp(sm.getInt(kKeyText, kTextDefault), kTextMin, kTextMax);
        r.level = std::clamp(sm.getInt(kKeyLevel, 5), 3, 5);
        r.count = std::clamp(sm.getInt(kKeyCount, kCountDefault), kCountMin, kCountMax);
    }
    r.met.clear();
    Kotoba::Learn::loadMet(r.progressPath, r.met);
    r.firstDay = r.met.empty();
    r.err.clear();
    r.pending.clear();
    r.queue.clear();
    r.missed.clear();
    r.tomorrow.clear();
    r.at = 0;
    r.secondLook = false;
    r.looseDone = false;
    r.shown = r.right = r.wrong = r.blank = r.recovered = 0;
    r.phase = Phase::Start;
    s_active = true;
}

void close()
{
    Run &r = run();
    if (r.phase == Phase::Encounter || r.phase == Phase::Reveal || r.phase == Phase::Offer)
    {
        // Mid-run: what was met stays met.
        Kotoba::Learn::saveMet(r.progressPath, r.met);
    }
    joinWorker(r);
    r.phase = Phase::Start;
    s_active = false;
}

bool active()
{
    return s_active;
}

Phase phase()
{
    return run().phase;
}

std::string currentWord()
{
    const Run &r = run();
    if ((r.phase == Phase::Encounter || r.phase == Phase::Reveal) && r.at < r.queue.size())
    {
        return r.queue[r.at].word;
    }
    return {};
}

void shutdown()
{
    Run &r = run();
    joinWorker(r);
    r.search.reset();
}

void draw()
{
    Run &r = run();
    if (r.phase == Phase::Dealing)
    {
        if (r.dealt.load(std::memory_order_acquire))
        {
            takeDeal(r);
        }
        else
        {
            scaleText(0.55f);
            centeredText("Dealing today's words");
            scaleText(1.0f);
            return;
        }
    }
    switch (r.phase)
    {
    case Phase::Start:
        drawStart(r);
        break;
    case Phase::Offer:
        drawOffer(r);
        break;
    case Phase::Encounter:
    case Phase::Reveal:
        drawCard(r);
        break;
    case Phase::Summary:
        drawSummary(r);
        break;
    case Phase::Dealing:
        break;
    }
}

} // namespace KaiwaUI::Learn
