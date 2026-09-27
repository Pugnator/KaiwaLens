/// @file proto_cli.cc
/// @brief The terminal driver for the card-game prototype lab.
///
/// Two ways to run a prototype: play it, or let bots play it a few hundred
/// times and print what happened. The second is the one that catches stalls
/// and dead loops, and it uses the same engine the human drives, so anything
/// it finds is reproducible from the same seed.

#include "proto_cli.hpp"

#include "dict_search.hpp"
#include "nihongo/proto_lab.hpp"

#include <cmath>
#include <iostream>
#include <string>

namespace
{

void printDecisionDensity(const Kotoba::Proto::SelfPlayStats &st)
{
    const int total = st.noChoice + st.withChoice;
    if (total == 0)
    {
        return;
    }
    const double choice = 100.0 * st.withChoice / total;
    std::cout << "  decision density: " << st.withChoice << "/" << total << " turns had a choice ("
              << static_cast<int>(std::lround(choice)) << "%)\n";
    std::cout << "    (GAME_RESEARCH/PAPER_PLAYTEST.md calls a design workable near 55%+;\n"
                 "     below ~35% most turns are forced and the game is playing itself)\n";
}

} // namespace

int runProtoLab(const std::string &gameName, uint32_t seed, int players, int worldSize, int maxFreq, int autoGames,
                int targetDegree)
{
    Kotoba::Proto::Game game{};
    if (!Kotoba::Proto::gameFromName(gameName, game))
    {
        std::cerr << "Unknown prototype '" << gameName << "'. Try: scopa gofish trick claim blind\n";
        return 2;
    }

    auto search = Search::DictSearch::sharedInstance();
    if (!search)
    {
        std::cerr << "No dictionaries. Run `kaiwa_cli --update` first.\n";
        return 1;
    }

    Kotoba::Proto::World world;
    std::string err;
    std::cout << "building a world of " << worldSize << " kanji (freq<=" << maxFreq << ", seed " << seed << ")…\n";
    if (!Kotoba::Proto::buildWorld(*search, worldSize, maxFreq, seed, world, err, targetDegree))
    {
        std::cerr << "Could not build a world: " << err << "\n";
        return 1;
    }
    const double avgDeg = world.kanji.empty() ? 0.0
                                              : 2.0 * static_cast<double>(world.graph.words.size()) /
                                                    static_cast<double>(world.kanji.size());
    std::cout << "world: " << world.kanji.size() << " kanji, " << world.graph.words.size() << " compounds, avg degree "
              << static_cast<int>(std::lround(avgDeg)) << "\n";

    if (autoGames > 0)
    {
        std::cout << "\nself-play: " << autoGames << " games of " << gameName << " at " << players << " seats\n";
        const auto st = Kotoba::Proto::selfPlay(game, world, players, seed, autoGames);
        std::cout << "  games " << st.games << "   mean turns " << st.meanTurns << "   stalls " << st.stalls << "\n";
        printDecisionDensity(st);
        std::cout << "  wins by seat:";
        for (std::size_t i = 0; i < st.wins.size(); ++i)
        {
            std::cout << " s" << i << "=" << st.wins[i];
        }
        std::cout << "   draws=" << st.draws << "\n";
        std::cout << "  total points:";
        for (std::size_t i = 0; i < st.points.size(); ++i)
        {
            std::cout << " s" << i << "=" << st.points[i];
        }
        std::cout << "\n";
        if (!st.note.empty())
        {
            std::cout << "  note: " << st.note << "\n";
        }
        return st.stalls > 0 ? 3 : 0;
    }

    auto match = Kotoba::Proto::makeMatch(game, world, seed, players, 0);
    if (!match)
    {
        std::cerr << "Could not start that prototype.\n";
        return 1;
    }

    std::cout << "\n" << match->rules() << "\n";
    std::cout << "(type 'quit' to stop, 'rules' to reprint)\n";

    while (!match->over())
    {
        // Bots act until it is the human's turn.
        while (!match->over() && match->seatToAct() != 0)
        {
            const int seat = match->seatToAct();
            const std::string cmd = match->botCommand(seat);
            if (cmd.empty())
            {
                std::cout << "seat " << seat << " cannot move.\n";
                break;
            }
            std::string out;
            if (!match->command(cmd, out))
            {
                std::cout << "[engine] seat " << seat << " proposed an illegal move: " << cmd << " (" << out << ")\n";
                break;
            }
            std::cout << "cpu " << seat << ": " << cmd << "   -> " << out << "\n";
        }
        if (match->over())
        {
            break;
        }

        std::cout << "\n" << match->render() << "\n> " << std::flush;
        std::string line;
        if (!std::getline(std::cin, line))
        {
            break;
        }
        // Piped input on Windows arrives with the CR still attached, which
        // turned "quit" into "quit\r" and made the driver un-scriptable; and
        // PowerShell puts a UTF-8 BOM on the first line, which turned "play"
        // into a word no verb matches.
        if (line.rfind("\xEF\xBB\xBF", 0) == 0)
        {
            line.erase(0, 3);
        }
        while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' '))
        {
            line.pop_back();
        }
        if (line == "quit")
        {
            return 0;
        }
        if (line == "rules")
        {
            std::cout << match->rules() << "\n";
            continue;
        }
        if (line.empty())
        {
            continue;
        }
        std::string out;
        if (!match->command(line, out))
        {
            std::cout << "  " << out << "\n";
            continue;
        }
        std::cout << "  " << out << "\n";
    }

    std::cout << "\n" << match->render() << "\n" << match->result() << "\n";
    return 0;
}
