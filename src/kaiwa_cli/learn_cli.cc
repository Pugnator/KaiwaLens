/// @file learn_cli.cc
/// @brief The terminal driver for a day's run of new words.
///
/// One card at a time: the sentence, the parts you hold, a prompt for the
/// meaning, then the reveal. Nothing is scored except whether the guess came
/// before the reveal. The words met are appended to the progress file so
/// tomorrow's batch can lean on them.

#include "learn_cli.hpp"

#include "dict_search.hpp"
#include "nihongo/learn_run.hpp"

#include <iostream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace
{

/// "N5" | "5" | "5,4,3" | "N5,N4" -> {5, 4, 3}; empty on anything else.
std::vector<int> parseLevels(const std::string &text)
{
    std::vector<int> out;
    std::stringstream ss(text);
    std::string item;
    while (std::getline(ss, item, ','))
    {
        if (!item.empty() && (item[0] == 'N' || item[0] == 'n'))
        {
            item.erase(0, 1);
        }
        if (item.size() != 1 || item[0] < '1' || item[0] > '5')
        {
            return {};
        }
        out.push_back(item[0] - '0');
    }
    return out;
}

std::string readLine()
{
    std::string line;
    if (!std::getline(std::cin, line))
    {
        return "quit";
    }
    // Same two Windows hazards proto_cli.cc met: a BOM on the first piped
    // line, and a CR on every one.
    if (line.rfind("\xEF\xBB\xBF", 0) == 0)
    {
        line.erase(0, 3);
    }
    while (!line.empty() && (line.back() == '\r' || line.back() == ' '))
    {
        line.pop_back();
    }
    return line;
}

int simulate(Search::DictSearch &search, const std::vector<int> &levels, int count, uint32_t seed, int days)
{
    std::string err;
    const auto stats = Kotoba::Learn::simulateDays(search, levels, count, days, seed, err);
    if (stats.empty())
    {
        std::cerr << "Could not deal: " << err << "\n";
        return 1;
    }
    std::cout << "simulating " << days << " days of " << count << " words\n\n";
    std::cout << "  day  cards  arrive next to a held kanji  kana-only  with sentence\n";
    int total = 0;
    int known = 0;
    int kana = 0;
    for (const auto &d : stats)
    {
        const int kanjiCards = d.cards - d.kanaOnly;
        const int pct = kanjiCards ? d.withKnownPart * 100 / kanjiCards : 0;
        std::cout << "  " << d.day << "\t" << d.cards << "\t" << d.withKnownPart << "/" << kanjiCards << " (" << pct
                  << "%)\t\t" << d.kanaOnly << "\t" << d.withSentence << "\n";
        total += kanjiCards;
        known += d.withKnownPart;
        kana += d.kanaOnly;
    }
    if (total)
    {
        std::cout << "\n  over the run: " << known * 100 / total << "% of kanji-bearing words arrived next to a kanji "
                  << "already held; " << kana << " kana-only words dealt.\n";
    }
    return 0;
}

} // namespace

int runLearn(const std::string &levelText, int count, uint32_t seed, const std::string &progressPath, int autoDays)
{
    const auto levels = parseLevels(levelText);
    if (levels.empty() || count <= 0)
    {
        std::cerr << "Levels look like N5, or 5,4,3; count must be positive.\n";
        return 2;
    }
    auto search = Search::DictSearch::sharedInstance();
    if (!search)
    {
        std::cerr << "No dictionaries. Run `kaiwa_cli --update` first.\n";
        return 1;
    }
    if (autoDays > 0)
    {
        return simulate(*search, levels, count, seed ? seed : 1, autoDays);
    }

    std::set<std::string> met;
    Kotoba::Learn::loadMet(progressPath, met);
    if (seed == 0)
    {
        seed = static_cast<uint32_t>(met.size()) + 1;
    }

    std::vector<Kotoba::Learn::Card> batch;
    std::string err;
    if (!Kotoba::Learn::dealBatch(*search, levels, met, count, seed, batch, err))
    {
        std::cerr << "Could not deal: " << err << "\n";
        return 1;
    }

    std::cout << "you have met " << met.size() << " words; " << batch.size() << " new ones today (" << levelText
              << ")\n";
    std::cout << "Guess the meaning in English before it is shown. Enter alone = no idea. 'quit' stops and keeps "
                 "what you met.\n\n";

    int guessed = 0;
    int shown = 0;
    for (const auto &card : batch)
    {
        std::cout << (shown + 1) << "/" << batch.size() << "  " << Kotoba::Learn::renderEncounter(card);
        std::cout << "      meaning? " << std::flush;
        const std::string guess = readLine();
        if (guess == "quit")
        {
            break;
        }
        ++shown;
        const bool hit = !guess.empty() && Kotoba::Learn::guessMatches(guess, card.gloss);
        if (hit)
        {
            ++guessed;
            std::cout << "      right.\n";
        }
        else if (guess.empty())
        {
            std::cout << "      here it is:\n";
        }
        else
        {
            std::cout << "      no.\n";
        }
        std::cout << Kotoba::Learn::renderReveal(card) << "\n";
        met.insert(card.word);
    }

    std::cout << "met " << shown << " words today; guessed " << guessed << " before the reveal.\n";
    if (!Kotoba::Learn::saveMet(progressPath, met))
    {
        std::cerr << "Could not write " << progressPath << "\n";
        return 1;
    }
    std::cout << "progress: " << progressPath << " (" << met.size() << " words met)\n";
    return 0;
}
