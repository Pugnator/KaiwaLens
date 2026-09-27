/**
 * @file kotoba_match_log.cc
 * @brief The match record (see kotoba_match_log.hpp).
 */

#include "nihongo/kotoba_match_log.hpp"
#include "nihongo/kotoba_jukugo.hpp"
#include "logger/log.hpp"

#include <chrono>
#include <ctime> // std::tm, localtime_s/localtime_r, std::strftime
#include <filesystem>
#include <format>
#include <fstream>

namespace Kotoba::Jukugo
{
namespace
{
/// "20260825-143512" — sortable, and unique enough for one machine.
///
/// Deliberately not std::chrono::current_zone(). MSVC's standard library
/// implements the time-zone database by loading icu.dll, which Windows only
/// ships from 10 1903 (build 18362); on 1809 - Enterprise LTSC among them -
/// the call throws "The specified module could not be found" and takes the
/// whole match log with it. libstdc++ carries its own database, so the GCC
/// build never noticed, and the failure would have reached users of an MSVC
/// build on LTSC rather than a developer (#381).
///
/// localtime_s/localtime_r is what the rest of the codebase already uses for
/// exactly this (kotoba_battle.cc), needs no external database, and is the
/// same answer on every Windows.
std::string stamp()
{
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm local{};
#ifdef _WIN32
    localtime_s(&local, &now);
#else
    localtime_r(&now, &local);
#endif
    char buffer[32] = {};
    (void)std::strftime(buffer, sizeof(buffer), "%Y%m%d-%H%M%S", &local);
    return buffer;
}

std::string join(const std::vector<std::string> &cards)
{
    std::string out;
    for (const auto &c : cards)
    {
        out += c;
    }
    return out;
}
} // namespace

MatchLog::MatchLog(std::string dir) : dir_(std::move(dir))
{
    path_ = (std::filesystem::path(dir_) / std::format("session-{}.jkg", stamp())).string();
}

void MatchLog::write(const std::string &line)
{
    const std::lock_guard<std::mutex> lock(mutex_);
    if (broken_)
    {
        return;
    }
    try
    {
        if (!started_)
        {
            std::filesystem::create_directories(dir_);
        }
        std::ofstream out(path_, std::ios::app | std::ios::binary);
        if (!out)
        {
            broken_ = true; // say it once, then stay out of the way
            LOG_INFO("MatchLog: cannot write {}; logging disabled for this session\n", path_);
            return;
        }
        out << line << "\n";
        started_ = true;
    }
    catch (const std::exception &e)
    {
        broken_ = true;
        LOG_INFO("MatchLog: {}; logging disabled for this session\n", e.what());
    }
}

std::string MatchLog::plyPrefix()
{
    return std::format("{:>4}. ", ++ply_);
}

std::string MatchLog::trailer(const Match &m)
{
    return std::format(" c{:.2f} h{} y{} a{}", m.confidence, m.hand.size(), m.deck.size(), m.air);
}

void MatchLog::beginMatch(const Match &m, const std::string &mode, const std::string &opponent)
{
    ply_ = 0;
    ++matchNumber_;
    if (matchNumber_ > 1)
    {
        write("");
    }
    write(std::format("[Match \"{}\"]", matchNumber_));
    write(std::format("[Date \"{}\"]", stamp()));
    write(std::format("[Mode \"{}\"]", mode));
    write(std::format("[Opponent \"{}\"]", opponent));
    write(std::format("[Oya \"{}\"]", m.table));
    write(std::format("[Hand \"{}\"]", join(m.hand)));
    write(std::format("[CpuHand \"{}\"]", join(m.cpuHand)));
    write(std::format("[Yama \"{}\"]", join(m.deck)));
    // The deal's own claim about itself: what the certificate promised.
    write(std::format("[Plan \"{}\"]",
                      [&]
                      {
                          std::string plan;
                          for (const auto &w : m.plannedChain)
                          {
                              plan += plan.empty() ? w : (" " + w);
                          }
                          return plan;
                      }()));
}

void MatchLog::word(const Match &m, const PlayedWord &played)
{
    // 学生 (がくせい) +18* — the word, its reading, what it paid. The CPU
    // banks points on its own tally, so a "0" on its lines would be a
    // lie; its score is in the result headers.
    const std::string mark = played.discovered ? "*" : "";
    const std::string points = played.byPlayer ? std::format(" +{}", played.points) : std::string();
    write(std::format("{}{} {} ({}){}{}{}", plyPrefix(), played.byPlayer ? "P" : "C", played.surface, played.reading,
                      points, mark, trailer(m)));
}

void MatchLog::invalid(const Match &m, const std::string &left, const std::string &right, bool defenseOpened)
{
    write(std::format("{}! {}{} not-a-word{}{}", plyPrefix(), left, right,
                      defenseOpened ? " -> defense" : " -> penalty", trailer(m)));
}

void MatchLog::defense(const Match &m, const std::string &verdict, const std::string &truth)
{
    write(std::format("{}D {}{}{}", plyPrefix(), verdict, truth.empty() ? "" : (" [" + truth + "]"), trailer(m)));
}

void MatchLog::exchanged(const Match &m, const std::string &card, bool byPlayer)
{
    write(std::format("{}{} out:{}{}", plyPrefix(), byPlayer ? "X" : "E", card, trailer(m)));
}

void MatchLog::broke(const Match &m, bool wasCut, bool correct, const std::string &from, const std::string &to,
                     const std::string &detail)
{
    // No lock here: write() takes mutex_ itself, like every method above.
    // Locking first self-deadlocked the UI thread on the first logged cut
    // (found by gdb on a hung playtest, of course).
    const char *verdict = !wasCut ? "" : correct ? " radical" : " missed";
    write(std::format("{}{} {}>{}{}{}{}", plyPrefix(), wasCut ? "T" : "K", from, to, verdict, detail, trailer(m)));
}

void MatchLog::hint(const Match &m, const std::string &card)
{
    write(std::format("{}H shows:{}{}", plyPrefix(), card, trailer(m)));
}

void MatchLog::beginMatch(const std::string &mode, const std::string &opponent,
                          const std::vector<std::pair<std::string, std::string>> &headers)
{
    ply_ = 0;
    ++matchNumber_;
    if (matchNumber_ > 1)
    {
        write("");
    }
    write(std::format("[Match \"{}\"]", matchNumber_));
    write(std::format("[Date \"{}\"]", stamp()));
    write(std::format("[Mode \"{}\"]", mode));
    write(std::format("[Opponent \"{}\"]", opponent));
    for (const auto &[key, value] : headers)
    {
        write(std::format("[{} \"{}\"]", key, value));
    }
}

void MatchLog::ply(const std::string &line)
{
    write(plyPrefix() + line);
}

void MatchLog::closeMatch(const std::vector<std::pair<std::string, std::string>> &headers)
{
    for (const auto &[key, value] : headers)
    {
        write(std::format("[{} \"{}\"]", key, value));
    }
    write(std::format("[Plies \"{}\"]", ply_));
}

void MatchLog::endMatch(const Match &m)
{
    write(std::format("[Result \"{}\"]", m.playerWon ? "1-0" : "0-1"));
    write(std::format("[Score \"{}-{}\"]", m.score, m.cpuScore));
    write(std::format("[Outcome \"{}\"]", m.outcome));
    write(std::format("[Plies \"{}\"]", ply_));
    if (m.goingOutBonus != 0)
    {
        write(std::format("[GoingOut \"{:+}\"]", m.goingOutBonus));
    }
}

} // namespace Kotoba::Jukugo
