/// @file proto_claim.cc
/// @brief P04 Claim — simultaneous commitment to homophone slots.
///
/// PROTOTYPE_04.md. Scoring is by uniqueness: everyone knows the obvious word
/// for a reading, so the obvious answer is the contested one and scores
/// nothing. Neglected slots accrue value, which is the incentive to learn the
/// long tail rather than the first answer.

#include "nihongo/proto_lab.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>

namespace Kotoba::Proto
{
namespace
{

constexpr int kHand = 6;
constexpr int kSlots = 4;

class ClaimMatch final : public Match
{
  public:
    ClaimMatch(const World &w, uint32_t seed, int players, int humanSeat)
        : world_(w), rng_(seed ? seed : 1u), human_(humanSeat), seats_(players)
    {
        // Slots are readings that more than one word in this world shares —
        // without that, there is nothing to be uniquely right about.
        std::map<std::string, std::set<std::string>> byReading;
        for (const auto &kv : w.graph.words)
        {
            const Jukugo::Edge &e = kv.second;
            if (!e.reading.empty())
            {
                byReading[e.reading].insert(e.surface);
            }
        }
        for (const auto &kv : byReading)
        {
            if (kv.second.size() >= 2)
            {
                readingDeck_.push_back(kv.first);
            }
        }
        for (std::size_t i = readingDeck_.size(); i > 1; --i)
        {
            std::swap(readingDeck_[i - 1], readingDeck_[Jukugo::nextRand32(rng_) % i]);
        }
        byReading_ = std::move(byReading);

        deck_ = w.kanji;
        for (std::size_t i = deck_.size(); i > 1; --i)
        {
            std::swap(deck_[i - 1], deck_[Jukugo::nextRand32(rng_) % i]);
        }
        hands_.assign(static_cast<std::size_t>(seats_), {});
        chips_.assign(static_cast<std::size_t>(seats_), 0);
        pending_.assign(static_cast<std::size_t>(seats_), {-1, ""});
        for (int s = 0; s < seats_; ++s)
        {
            for (int i = 0; i < kHand; ++i)
            {
                drawCard(hands_[static_cast<std::size_t>(s)]);
            }
        }
        for (int i = 0; i < kSlots; ++i)
        {
            drawSlot();
        }
    }

    std::string rules() const override
    {
        return "P04 Claim\n"
               "  commit <slot#> <kanji>   secretly send a kanji to that reading\n"
               "Everyone commits, then all reveal. Your kanji scores if it is part of a word\n"
               "read that way. Two seats that pick the SAME WORD both score nothing.\n"
               "A slot nobody scored gains a chip. Most chips wins.";
    }

    std::string render() const override
    {
        std::ostringstream o;
        o << "slots:\n";
        for (std::size_t i = 0; i < slots_.size(); ++i)
        {
            o << "  " << i << ") " << slots_[i].reading << "   " << slots_[i].chips << " chip(s)\n";
        }
        for (int s = 0; s < seats_; ++s)
        {
            o << (s == human_ ? "you " : "cpu ") << s << "  chips " << chips_[static_cast<std::size_t>(s)];
            if (s == human_ || human_ < 0)
            {
                o << "   hand:";
                for (const auto &c : hands_[static_cast<std::size_t>(s)])
                {
                    o << ' ' << c;
                }
            }
            o << (pending_[static_cast<std::size_t>(s)].first >= 0 ? "   [committed]" : "");
            o << "\n";
        }
        o << "round " << round_ << "/" << kRounds;
        return o.str();
    }

    bool command(const std::string &line, std::string &out) override
    {
        std::istringstream in(line);
        std::string verb, card;
        int slot = -1;
        in >> verb >> slot >> card;
        if (verb != "commit")
        {
            out = "commands: commit <slot#> <kanji>";
            return false;
        }
        if (slot < 0 || slot >= static_cast<int>(slots_.size()))
        {
            out = "no such slot";
            return false;
        }
        auto &hand = hands_[static_cast<std::size_t>(turn_)];
        const auto it = std::find(hand.begin(), hand.end(), card);
        if (it == hand.end())
        {
            out = "you do not hold " + card;
            return false;
        }
        pending_[static_cast<std::size_t>(turn_)] = {slot, card};
        hand.erase(it);
        out = "committed";
        // Seats commit in sequence here (a terminal cannot be simultaneous),
        // but nobody sees another seat's choice until the reveal.
        if (++committed_ == seats_)
        {
            reveal(out);
        }
        else
        {
            turn_ = (turn_ + 1) % seats_;
        }
        return true;
    }

    std::string botCommand(int seat) const override
    {
        const auto &hand = hands_[static_cast<std::size_t>(seat)];
        if (hand.empty() || slots_.empty())
        {
            return "";
        }
        // Prefer a scoring commitment on the fattest slot it can serve.
        int bestSlot = -1, bestChips = -1;
        std::string bestCard;
        for (std::size_t si = 0; si < slots_.size(); ++si)
        {
            for (const auto &c : hand)
            {
                if (!wordFor(slots_[si].reading, c).empty() && slots_[si].chips > bestChips)
                {
                    bestChips = slots_[si].chips;
                    bestSlot = static_cast<int>(si);
                    bestCard = c;
                }
            }
        }
        if (bestSlot >= 0)
        {
            return "commit " + std::to_string(bestSlot) + " " + bestCard;
        }
        return "commit 0 " + hand.front();
    }

    int legalCount() const override
    {
        const auto &hand = hands_[static_cast<std::size_t>(turn_)];
        int n = 0;
        for (const auto &c : hand)
        {
            for (const auto &s : slots_)
            {
                n += wordFor(s.reading, c).empty() ? 0 : 1;
            }
        }
        return n;
    }
    int seatToAct() const override
    {
        return turn_;
    }
    int seats() const override
    {
        return seats_;
    }
    bool over() const override
    {
        return round_ > kRounds || slots_.empty();
    }
    std::string result() const override
    {
        std::ostringstream o;
        o << "final chips:";
        for (int s = 0; s < seats_; ++s)
        {
            o << "  seat " << s << " " << chips_[static_cast<std::size_t>(s)];
        }
        return o.str();
    }
    std::vector<int> scores() const override
    {
        return chips_;
    }

  private:
    static constexpr int kRounds = 5;
    struct Slot
    {
        std::string reading;
        int chips = 1;
    };

    void drawCard(std::vector<std::string> &into)
    {
        if (!deck_.empty())
        {
            into.push_back(deck_.back());
            deck_.pop_back();
        }
    }
    void drawSlot()
    {
        if (!readingDeck_.empty())
        {
            slots_.push_back({readingDeck_.back(), 1});
            readingDeck_.pop_back();
        }
    }

    /// The word with this reading that @p kanji belongs to, or empty.
    std::string wordFor(const std::string &reading, const std::string &kanji) const
    {
        const auto it = byReading_.find(reading);
        if (it == byReading_.end())
        {
            return {};
        }
        for (const auto &surface : it->second)
        {
            if (surface.find(kanji) != std::string::npos)
            {
                return surface;
            }
        }
        return {};
    }

    void reveal(std::string &out)
    {
        std::ostringstream o;
        o << "reveal:";
        // Group by (slot, word) so identical words cancel.
        std::map<std::pair<int, std::string>, std::vector<int>> groups;
        for (int s = 0; s < seats_; ++s)
        {
            const auto &p = pending_[static_cast<std::size_t>(s)];
            if (p.first < 0)
            {
                continue;
            }
            groups[{p.first, wordFor(slots_[static_cast<std::size_t>(p.first)].reading, p.second)}].push_back(s);
        }
        std::set<int> scoredSlots;
        for (const auto &g : groups)
        {
            const int slot = g.first.first;
            const std::string &word = g.first.second;
            for (const int s : g.second)
            {
                const auto &p = pending_[static_cast<std::size_t>(s)];
                if (word.empty())
                {
                    o << "  s" << s << " " << p.second << " x(no word)";
                }
                else if (g.second.size() > 1)
                {
                    o << "  s" << s << " " << word << " x(collision)";
                }
                else
                {
                    chips_[static_cast<std::size_t>(s)] += slots_[static_cast<std::size_t>(slot)].chips;
                    scoredSlots.insert(slot);
                    o << "  s" << s << " " << word << " +" << slots_[static_cast<std::size_t>(slot)].chips;
                }
            }
        }
        // Neglected slots fatten; scored slots are replaced.
        std::vector<Slot> next;
        for (std::size_t i = 0; i < slots_.size(); ++i)
        {
            if (scoredSlots.count(static_cast<int>(i)))
            {
                continue;
            }
            Slot s = slots_[i];
            s.chips += 1;
            next.push_back(s);
        }
        const std::size_t replaced = slots_.size() - next.size();
        slots_ = next;
        for (std::size_t i = 0; i < replaced; ++i)
        {
            drawSlot();
        }

        for (int s = 0; s < seats_; ++s)
        {
            pending_[static_cast<std::size_t>(s)] = {-1, ""};
            while (static_cast<int>(hands_[static_cast<std::size_t>(s)].size()) < kHand && !deck_.empty())
            {
                drawCard(hands_[static_cast<std::size_t>(s)]);
            }
        }
        committed_ = 0;
        ++round_;
        turn_ = 0;
        out += "  " + o.str();
    }

    const World &world_;
    uint32_t rng_;
    int human_;
    int seats_;
    int turn_ = 0;
    int round_ = 1;
    int committed_ = 0;
    std::vector<std::string> deck_;
    std::vector<std::string> readingDeck_;
    std::map<std::string, std::set<std::string>> byReading_;
    std::vector<Slot> slots_;
    std::vector<std::vector<std::string>> hands_;
    std::vector<int> chips_;
    std::vector<std::pair<int, std::string>> pending_;
};

} // namespace

std::unique_ptr<Match> makeClaim(const World &w, uint32_t seed, int players, int humanSeat)
{
    return std::make_unique<ClaimMatch>(w, seed, players, humanSeat);
}

} // namespace Kotoba::Proto
