/// @file learn_cli.cc
/// @brief The terminal driver for a day's run of new words.
///
/// The day is a hierarchy of short rounds inside a longer one (Schell, Lens
/// of Time): pick a cluster, meet its words one at a time, see how the
/// cluster went; then the loose words; then a second look at what was
/// missed, in a different sentence; then the day's summary and a glimpse
/// of tomorrow's anchors. Nothing is scored except whether the guess came
/// before the reveal, and a second-look guess is never counted as a first.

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

constexpr std::size_t kOffered = 3;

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
    std::cout << "  day  cards  clusters  from the textbook  next to a held kanji  kana-only  with sentence\n";
    int total = 0;
    int known = 0;
    int kana = 0;
    int clusters = 0;
    int fromBook = 0;
    for (const auto &d : stats)
    {
        const int kanjiCards = d.cards - d.kanaOnly;
        const int pct = kanjiCards ? d.withHeldPart * 100 / kanjiCards : 0;
        std::cout << "  " << d.day << "\t" << d.cards << "\t" << d.clusters << "\t" << d.textbookAnchors << "/"
                  << d.clusters << "\t\t" << d.withHeldPart << "/" << kanjiCards << " (" << pct << "%)\t\t"
                  << d.kanaOnly << "\t" << d.withSentence << "\n";
        total += kanjiCards;
        known += d.withHeldPart;
        kana += d.kanaOnly;
        clusters += d.clusters;
        fromBook += d.textbookAnchors;
    }
    if (total)
    {
        std::cout << "\n  over the run: " << known * 100 / total << "% of kanji-bearing words arrived next to a kanji "
                  << "already held; " << fromBook << " of " << clusters << " anchors came from the textbooks; " << kana
                  << " kana-only words dealt.\n";
    }
    return 0;
}

/// One card: encounter, guess, reveal. Returns 1 right, 0 wrong, -1 blank;
/// sets quit when the learner stops.
int meet(const Kotoba::Learn::Card &card, const std::string &label, bool &quit)
{
    std::cout << label << Kotoba::Learn::renderEncounter(card);
    std::cout << "      meaning? " << std::flush;
    const std::string guess = readLine();
    if (guess == "quit")
    {
        quit = true;
        return -1;
    }
    int result;
    if (guess.empty())
    {
        result = -1;
        std::cout << "      here it is:\n";
    }
    else if (Kotoba::Learn::guessMatches(guess, card.gloss))
    {
        result = 1;
        std::cout << "      right.\n";
    }
    else
    {
        result = 0;
        std::cout << "      no.\n";
    }
    std::cout << Kotoba::Learn::renderReveal(card) << "\n";
    return result;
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
    const bool firstDay = met.empty();
    if (seed == 0)
    {
        seed = static_cast<uint32_t>(met.size()) + 1;
    }

    Kotoba::Learn::Day day;
    std::string err;
    if (!Kotoba::Learn::dealDay(*search, levels, met, count, seed, day, err))
    {
        std::cerr << "Could not deal: " << err << "\n";
        return 1;
    }

    std::cout << "you have met " << met.size() << " words; " << day.size() << " new ones today (" << levelText << ") in "
              << day.clusters.size() << " clusters\n";
    if (firstDay)
    {
        // Cooper: beginners do not stay beginners. The instructions are for
        // the first day only; after that the prompts carry the run.
        std::cout << "Each cluster is a few words sharing one kanji. Pick the cluster, then guess each word's meaning\n"
                     "in English before it is shown. Enter alone = no idea. Words you miss come back once, in another\n"
                     "sentence, at the end. 'quit' stops and keeps what you met.\n";
    }
    std::cout << "\n";

    int right = 0;
    int wrong = 0;
    int blank = 0;
    int shown = 0;
    std::vector<Kotoba::Learn::Card> missed;
    bool quit = false;

    const auto meetAndRecord = [&](Kotoba::Learn::Card &card, const std::string &label)
    {
        Kotoba::Learn::annotate(card, met);
        const int r = meet(card, label, quit);
        if (quit)
        {
            return;
        }
        ++shown;
        met.insert(card.word);
        if (r == 1)
        {
            ++right;
        }
        else
        {
            (r == 0 ? wrong : blank)++;
            missed.push_back(card);
        }
    };

    // Clusters, in the order the learner picks them.
    std::vector<Kotoba::Learn::Cluster> pending = std::move(day.clusters);
    while (!pending.empty() && !quit)
    {
        const std::size_t offered = std::min(kOffered, pending.size());
        std::size_t pick = 0;
        if (offered > 1)
        {
            std::cout << "next cluster? (" << pending.size() << " left)\n";
            for (std::size_t i = 0; i < offered; ++i)
            {
                std::cout << "  " << (i + 1) << ") " << Kotoba::Learn::renderAnchor(pending[i]) << "\n";
            }
            std::cout << "> " << std::flush;
            const std::string choice = readLine();
            if (choice == "quit")
            {
                quit = true;
                break;
            }
            if (choice.size() == 1 && choice[0] >= '1' && choice[0] < static_cast<char>('1' + offered))
            {
                pick = static_cast<std::size_t>(choice[0] - '1');
            }
        }
        Kotoba::Learn::Cluster cluster = std::move(pending[pick]);
        pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(pick));

        std::cout << "\n== " << Kotoba::Learn::renderAnchor(cluster) << " ==\n";
        int clusterRight = 0;
        int clusterShown = 0;
        for (auto &card : cluster.cards)
        {
            const int before = right;
            meetAndRecord(card, "  " + std::to_string(clusterShown + 1) + "/" + std::to_string(cluster.cards.size()) +
                                    "  ");
            if (quit)
            {
                break;
            }
            ++clusterShown;
            clusterRight += right - before;
        }
        if (!quit)
        {
            std::cout << "   " << cluster.anchor << ": " << clusterRight << " of " << clusterShown
                      << " guessed before the reveal\n\n";
        }
    }

    if (!quit && !day.loose.empty())
    {
        std::cout << "== a few on their own ==\n";
        int n = 0;
        for (auto &card : day.loose)
        {
            meetAndRecord(card, "  " + std::to_string(++n) + "/" + std::to_string(day.loose.size()) + "  ");
            if (quit)
            {
                break;
            }
        }
        std::cout << "\n";
    }

    // The second look: the same words, another sentence, no first-time
    // credit. Once only - a third would be drilling, and the point of the
    // day was to meet them.
    int recovered = 0;
    if (!quit && !missed.empty())
    {
        std::cout << "== second look: " << missed.size() << " you missed, in another sentence ==\n";
        int n = 0;
        for (auto &card : missed)
        {
            Kotoba::Learn::otherSentence(*search, card);
            Kotoba::Learn::annotate(card, met);
            const int r = meet(card, "  " + std::to_string(++n) + "/" + std::to_string(missed.size()) + "  ", quit);
            if (quit)
            {
                break;
            }
            if (r == 1)
            {
                ++recovered;
            }
        }
        std::cout << "\n";
    }

    std::cout << "met " << shown << " words today: " << right << " guessed before the reveal, " << wrong << " wrong, "
              << blank << " no idea";
    if (!missed.empty() && !quit)
    {
        std::cout << "; " << recovered << " of " << missed.size() << " came back on the second look";
    }
    std::cout << ".\n";

    if (!Kotoba::Learn::saveMet(progressPath, met))
    {
        std::cerr << "Could not write " << progressPath << "\n";
        return 1;
    }
    std::cout << "progress: " << progressPath << " (" << met.size() << " words met)\n";

    // Curiosity (Schell, Lens #4): leave a question open for tomorrow.
    Kotoba::Learn::Day next;
    if (!quit && Kotoba::Learn::dealDay(*search, levels, met, count, seed + 1, next, err) && !next.clusters.empty())
    {
        std::cout << "tomorrow leans on:";
        for (std::size_t i = 0; i < std::min(kOffered, next.clusters.size()); ++i)
        {
            std::cout << (i ? ", " : " ") << next.clusters[i].anchor;
        }
        std::cout << "\n";
    }
    return 0;
}
