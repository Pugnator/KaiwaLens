/// @file proto_trick.cc
/// @brief P03 Reading Trick — the suit is an ON reading, chosen by the leader.
///
/// PROTOTYPE_03.md. Two ideas carry it: "can I follow?" is a retrieval
/// question ("do I hold a kanji read コウ?"), and a polyphonic kanji can be led
/// as either of its readings, which is a strategic use of a fact ordinary
/// study under-teaches. Scoring is inverted so a large vocabulary must be
/// managed rather than merely owned.

#include "nihongo/proto_lab.hpp"

#include <algorithm>
#include <sstream>

namespace Kotoba::Proto
{
namespace
{

class TrickMatch final : public Match
{
  public:
    TrickMatch(const World &w, uint32_t seed, int players, int humanSeat)
        : world_(w), rng_(seed ? seed : 1u), human_(humanSeat), seats_(players)
    {
        // Only kanji the corpus gives an ON reading can be cards here.
        std::vector<std::string> pool;
        for (const auto &k : w.kanji)
        {
            const auto it = w.readings.find(k);
            if (it != w.readings.end() && !it->second.on.empty())
            {
                pool.push_back(k);
            }
        }
        for (std::size_t i = pool.size(); i > 1; --i)
        {
            std::swap(pool[i - 1], pool[Jukugo::nextRand32(rng_) % i]);
        }
        const int per = std::max(3, static_cast<int>(pool.size()) / std::max(1, seats_));
        const int use = std::min<int>(static_cast<int>(pool.size()), per * seats_);
        hands_.assign(static_cast<std::size_t>(seats_), {});
        for (int i = 0; i < use; ++i)
        {
            hands_[static_cast<std::size_t>(i % seats_)].push_back(pool[static_cast<std::size_t>(i)]);
        }
        // Penalty cards: the best-connected kanji in this world stand in for
        // "most common". Degree is the frequency signal the world already has.
        std::vector<std::pair<int, std::string>> byDeg;
        for (int i = 0; i < use; ++i)
        {
            byDeg.push_back({w.graph.degree(pool[static_cast<std::size_t>(i)]), pool[static_cast<std::size_t>(i)]});
        }
        std::sort(byDeg.rbegin(), byDeg.rend());
        for (std::size_t i = 0; i < byDeg.size() / 4 + 1 && i < byDeg.size(); ++i)
        {
            penalty_.insert(byDeg[i].second);
        }
        taken_.assign(static_cast<std::size_t>(seats_), 0);
    }

    std::string rules() const override
    {
        return "P03 Reading Trick\n"
               "  lead <kanji> <ON-READING>   start a trick; you pick which of its readings is the suit\n"
               "  play <kanji>                follow that reading if you can; otherwise anything\n"
               "The LAST seat that followed suit wins the trick (there is no rank).\n"
               "Cards marked * are penalties: each one you win is -1. Lowest score wins.";
    }

    std::string render() const override
    {
        std::ostringstream o;
        if (suit_.empty())
        {
            o << "no trick in progress - seat " << turn_ << " leads\n";
        }
        else
        {
            o << "suit: " << suit_ << "   trick:";
            for (const auto &p : trick_)
            {
                o << ' ' << p.second << "(s" << p.first << ")";
            }
            o << "\n";
        }
        for (int s = 0; s < seats_; ++s)
        {
            o << (s == human_ ? "you " : "cpu ") << s << "  penalties " << taken_[static_cast<std::size_t>(s)];
            if (s == human_ || human_ < 0)
            {
                o << "   hand:";
                for (const auto &c : hands_[static_cast<std::size_t>(s)])
                {
                    o << ' ' << c << (penalty_.count(c) ? "*" : "") << readingsOf(c);
                }
            }
            else
            {
                o << "   hand: " << hands_[static_cast<std::size_t>(s)].size();
            }
            o << "\n";
        }
        o << "to act: seat " << turn_;
        return o.str();
    }

    bool command(const std::string &line, std::string &out) override
    {
        std::istringstream in(line);
        std::string verb, card, reading;
        in >> verb >> card >> reading;
        auto &hand = hands_[static_cast<std::size_t>(turn_)];
        const auto it = std::find(hand.begin(), hand.end(), card);
        if (it == hand.end())
        {
            out = "you do not hold " + card;
            return false;
        }

        if (suit_.empty())
        {
            if (verb != "lead")
            {
                out = "you are leading: lead <kanji> <ON-READING>";
                return false;
            }
            const auto ons = onOf(card);
            if (std::find(ons.begin(), ons.end(), reading) == ons.end())
            {
                out = card + " is not read " + reading + " - its ON readings are" + readingsOf(card);
                return false;
            }
            suit_ = reading;
            out = "led " + card + " as " + reading;
        }
        else
        {
            if (verb != "play")
            {
                out = "a trick is in progress: play <kanji>";
                return false;
            }
            if (!hasSuit(*it) && canFollow(turn_))
            {
                out = card + " is not read " + suit_ + ", and you hold one that is. You must follow.";
                return false;
            }
            out = "played " + card;
        }
        trick_.push_back({turn_, card});
        hand.erase(it);
        if (static_cast<int>(trick_.size()) == seats_)
        {
            resolve(out);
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
        if (hand.empty())
        {
            return "";
        }
        if (suit_.empty())
        {
            // Lead a non-penalty card, on its rarest reading.
            for (const auto &c : hand)
            {
                if (!penalty_.count(c))
                {
                    const auto ons = onOf(c);
                    if (!ons.empty())
                    {
                        return "lead " + c + " " + ons.front();
                    }
                }
            }
            const auto ons = onOf(hand.front());
            return ons.empty() ? "" : "lead " + hand.front() + " " + ons.front();
        }
        // Follow if obliged; prefer shedding a penalty when not.
        if (canFollow(seat))
        {
            for (const auto &c : hand)
            {
                if (hasSuit(c))
                {
                    return "play " + c;
                }
            }
        }
        for (const auto &c : hand)
        {
            if (penalty_.count(c))
            {
                return "play " + c;
            }
        }
        return "play " + hand.front();
    }

    int legalCount() const override
    {
        const auto &hand = hands_[static_cast<std::size_t>(turn_)];
        if (suit_.empty())
        {
            int n = 0;
            for (const auto &c : hand)
            {
                n += static_cast<int>(onOf(c).size());
            }
            return n;
        }
        if (canFollow(turn_))
        {
            return static_cast<int>(std::count_if(hand.begin(), hand.end(), [&](const auto &c) { return hasSuit(c); }));
        }
        return static_cast<int>(hand.size());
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
        return std::all_of(hands_.begin(), hands_.end(), [](const auto &h) { return h.empty(); });
    }
    std::string result() const override
    {
        std::ostringstream o;
        o << "final penalties:";
        for (int s = 0; s < seats_; ++s)
        {
            o << "  seat " << s << " " << taken_[static_cast<std::size_t>(s)];
        }
        return o.str();
    }
    std::vector<int> scores() const override
    {
        std::vector<int> v;
        for (const int t : taken_)
        {
            v.push_back(-t); // lowest penalty wins
        }
        return v;
    }

  private:
    std::vector<std::string> onOf(const std::string &k) const
    {
        const auto it = world_.readings.find(k);
        return it == world_.readings.end() ? std::vector<std::string>{} : it->second.on;
    }
    std::string readingsOf(const std::string &k) const
    {
        const auto ons = onOf(k);
        if (ons.empty())
        {
            return "";
        }
        std::string s = "[";
        for (std::size_t i = 0; i < ons.size(); ++i)
        {
            s += (i ? "/" : "") + ons[i];
        }
        return s + "]";
    }
    bool hasSuit(const std::string &k) const
    {
        const auto ons = onOf(k);
        return std::find(ons.begin(), ons.end(), suit_) != ons.end();
    }
    bool canFollow(int seat) const
    {
        const auto &h = hands_[static_cast<std::size_t>(seat)];
        return std::any_of(h.begin(), h.end(), [&](const auto &c) { return hasSuit(c); });
    }
    void resolve(std::string &out)
    {
        int winner = trick_.front().first;
        for (const auto &p : trick_)
        {
            if (hasSuit(p.second))
            {
                winner = p.first; // last follower
            }
        }
        int pen = 0;
        for (const auto &p : trick_)
        {
            pen += penalty_.count(p.second) ? 1 : 0;
        }
        taken_[static_cast<std::size_t>(winner)] += pen;
        out += "  -> seat " + std::to_string(winner) + " takes the trick";
        if (pen)
        {
            out += " (+" + std::to_string(pen) + " penalty)";
        }
        trick_.clear();
        suit_.clear();
        turn_ = winner;
    }

    const World &world_;
    uint32_t rng_;
    int human_;
    int seats_;
    int turn_ = 0;
    std::string suit_;
    std::vector<std::pair<int, std::string>> trick_;
    std::vector<std::vector<std::string>> hands_;
    std::vector<int> taken_;
    std::set<std::string> penalty_;
};

} // namespace

std::unique_ptr<Match> makeTrick(const World &w, uint32_t seed, int players, int humanSeat)
{
    return std::make_unique<TrickMatch>(w, seed, players, humanSeat);
}

} // namespace Kotoba::Proto
