/// @file proto_blind.cc
/// @brief P05 Blind Kanji — cooperative; you cannot see your own cards.
///
/// PROTOTYPE_05.md, and structurally Hanabi (stated openly in FINALISTS.md).
/// The contribution is that the clue vocabulary is the syllabus: the only
/// things a player may say are linguistic categories, so giving a useful clue
/// requires knowing the structure. The strong player must teach to win.

#include "nihongo/proto_lab.hpp"

#include <algorithm>
#include <sstream>

namespace Kotoba::Proto
{
namespace
{

constexpr int kHand = 4;
constexpr int kClues = 8;
constexpr int kMistakes = 3;

class BlindMatch final : public Match
{
  public:
    BlindMatch(const World &w, uint32_t seed, int players, int humanSeat)
        : world_(w), rng_(seed ? seed : 1u), human_(humanSeat), seats_(players)
    {
        deck_ = w.kanji;
        for (std::size_t i = deck_.size(); i > 1; --i)
        {
            std::swap(deck_[i - 1], deck_[Jukugo::nextRand32(rng_) % i]);
        }
        hands_.assign(static_cast<std::size_t>(seats_), {});
        for (int s = 0; s < seats_; ++s)
        {
            for (int i = 0; i < kHand; ++i)
            {
                draw(hands_[static_cast<std::size_t>(s)]);
            }
        }
        if (!deck_.empty())
        {
            head_ = deck_.back();
            deck_.pop_back();
            chain_.push_back(head_);
        }
    }

    std::string rules() const override
    {
        return "P05 Blind Kanji (cooperative)\n"
               "  clue <seat> follows          name their cards that continue the chain\n"
               "  clue <seat> on <READING>     name their cards with that ON reading\n"
               "  play <index>                 play one of YOUR cards (you cannot see it)\n"
               "  discard <index>              regain a clue token\n"
               "A clue costs a token. A play that does not continue the chain costs a mistake.\n"
               "Three mistakes ends it. Score = length of the chain.";
    }

    std::string render() const override
    {
        std::ostringstream o;
        o << "chain (" << chain_.size() << "):";
        for (const auto &c : chain_)
        {
            o << ' ' << c;
        }
        o << "\n  head: " << head_ << "    clues " << clues_ << "   mistakes " << mistakes_ << "/" << kMistakes
          << "   stock " << deck_.size() << "\n";
        for (int s = 0; s < seats_; ++s)
        {
            o << (s == human_ ? "you " : "cpu ") << s << ": ";
            const auto &h = hands_[static_cast<std::size_t>(s)];
            for (std::size_t i = 0; i < h.size(); ++i)
            {
                // The inversion: your own cards are hidden FROM YOU.
                const bool mine = (s == human_);
                o << i << ")" << (mine ? std::string("??") : h[i]) << knownTag(s, i) << ' ';
            }
            o << "\n";
        }
        o << "to act: seat " << turn_;
        return o.str();
    }

    bool command(const std::string &line, std::string &out) override
    {
        std::istringstream in(line);
        std::string verb;
        in >> verb;
        if (verb == "clue")
        {
            int target = -1;
            std::string kind, arg;
            in >> target >> kind >> arg;
            if (clues_ <= 0)
            {
                out = "no clue tokens left - play or discard";
                return false;
            }
            if (target < 0 || target >= seats_ || target == turn_)
            {
                out = "clue another seat";
                return false;
            }
            auto &h = hands_[static_cast<std::size_t>(target)];
            std::vector<int> hit;
            if (kind == "follows")
            {
                for (std::size_t i = 0; i < h.size(); ++i)
                {
                    if (world_.word(head_, h[i]))
                    {
                        hit.push_back(static_cast<int>(i));
                    }
                }
            }
            else if (kind == "on")
            {
                for (std::size_t i = 0; i < h.size(); ++i)
                {
                    const auto it = world_.readings.find(h[i]);
                    if (it != world_.readings.end() &&
                        std::find(it->second.on.begin(), it->second.on.end(), arg) != it->second.on.end())
                    {
                        hit.push_back(static_cast<int>(i));
                    }
                }
            }
            else
            {
                out = "clue types: follows | on <READING>";
                return false;
            }
            if (hit.empty())
            {
                out = "a clue must name at least one card";
                return false;
            }
            --clues_;
            std::ostringstream o;
            o << "seat " << target << ": cards";
            for (const int i : hit)
            {
                o << ' ' << i;
                known_[{target, i}] = (kind == "follows") ? "playable" : arg;
            }
            o << (kind == "follows" ? " continue the chain" : " are read " + arg);
            out = o.str();
            advance();
            return true;
        }

        if (verb == "pass")
        {
            out = "passed";
            advance();
            return true;
        }

        int idx = -1;
        in >> idx;
        auto &hand = hands_[static_cast<std::size_t>(turn_)];
        if (idx < 0 || idx >= static_cast<int>(hand.size()))
        {
            out = "no such card index";
            return false;
        }
        const std::string card = hand[static_cast<std::size_t>(idx)];

        if (verb == "discard")
        {
            hand.erase(hand.begin() + idx);
            forget(turn_, idx);
            draw(hand);
            clues_ = std::min(kClues, clues_ + 1);
            out = "discarded " + card;
            advance();
            return true;
        }
        if (verb != "play")
        {
            out = "commands: clue | play <index> | discard <index>";
            return false;
        }

        const Jukugo::Edge *e = world_.word(head_, card);
        hand.erase(hand.begin() + idx);
        forget(turn_, idx);
        draw(hand);
        if (e == nullptr)
        {
            ++mistakes_;
            out = head_ + card + " is not a word - mistake " + std::to_string(mistakes_) + "/" +
                  std::to_string(kMistakes);
        }
        else
        {
            chain_.push_back(card);
            head_ = card;
            out = "played " + e->surface;
            if (!e->reading.empty())
            {
                out += " (" + e->reading + (e->meaning.empty() ? "" : ", " + e->meaning) + ")";
            }
            if (chain_.size() % 3 == 0)
            {
                clues_ = std::min(kClues, clues_ + 1);
                out += "  +1 clue";
            }
        }
        advance();
        return true;
    }

    std::string botCommand(int seat) const override
    {
        const auto &hand = hands_[static_cast<std::size_t>(seat)];
        if (hand.empty())
        {
            // An empty hand late in the deck is not a stall: this seat can
            // still spend a clue on someone who holds cards. Self-play found
            // 13 of these before the branch existed.
            if (clues_ > 0)
            {
                for (int t = 0; t < seats_; ++t)
                {
                    if (t != seat && !hands_[static_cast<std::size_t>(t)].empty())
                    {
                        for (const auto &c : hands_[static_cast<std::size_t>(t)])
                        {
                            if (world_.word(head_, c))
                            {
                                return "clue " + std::to_string(t) + " follows";
                            }
                        }
                    }
                }
            }
            return "pass";
        }
        // Play anything this seat has been TOLD is playable.
        for (std::size_t i = 0; i < hand.size(); ++i)
        {
            const auto it = known_.find({seat, static_cast<int>(i)});
            if (it != known_.end() && it->second == "playable")
            {
                return "play " + std::to_string(i);
            }
        }
        // Otherwise clue a neighbour who has a playable card.
        if (clues_ > 0)
        {
            for (int t = 0; t < seats_; ++t)
            {
                if (t == seat)
                {
                    continue;
                }
                const auto &h = hands_[static_cast<std::size_t>(t)];
                for (const auto &c : h)
                {
                    if (world_.word(head_, c))
                    {
                        return "clue " + std::to_string(t) + " follows";
                    }
                }
            }
        }
        return "discard 0";
    }

    int legalCount() const override
    {
        const auto &hand = hands_[static_cast<std::size_t>(turn_)];
        int n = static_cast<int>(hand.size()) * 2; // play or discard each
        if (clues_ > 0)
        {
            n += seats_ - 1;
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
        if (mistakes_ >= kMistakes)
        {
            return true;
        }
        // Hanabi's own end: once the stock is gone every seat gets one more
        // turn, then it stops. Without it a seat with an empty hand and no
        // useful clue can neither act nor pass, which self-play reported as
        // a stall 16 times in 300 games.
        return finalTurns_ == 0;
    }
    std::string result() const override
    {
        return "chain length " + std::to_string(chain_.size()) + (mistakes_ >= kMistakes ? " (3 mistakes)" : "");
    }
    std::vector<int> scores() const override
    {
        return std::vector<int>(static_cast<std::size_t>(seats_), static_cast<int>(chain_.size()));
    }

  private:
    void draw(std::vector<std::string> &into)
    {
        if (!deck_.empty())
        {
            into.push_back(deck_.back());
            deck_.pop_back();
        }
    }
    void advance()
    {
        if (deck_.empty() && finalTurns_ < 0)
        {
            finalTurns_ = seats_; // the last lap starts now
        }
        if (finalTurns_ > 0)
        {
            --finalTurns_;
        }
        turn_ = (turn_ + 1) % seats_;
    }
    void forget(int seat, int idx)
    {
        // Indices shift left after a removal; move what is known with them.
        std::map<std::pair<int, int>, std::string> next;
        for (const auto &kv : known_)
        {
            if (kv.first.first != seat)
            {
                next.insert(kv);
            }
            else if (kv.first.second < idx)
            {
                next.insert(kv);
            }
            else if (kv.first.second > idx)
            {
                next[{seat, kv.first.second - 1}] = kv.second;
            }
        }
        known_ = std::move(next);
    }
    std::string knownTag(int seat, std::size_t i) const
    {
        const auto it = known_.find({seat, static_cast<int>(i)});
        return it == known_.end() ? "" : ("<" + it->second + ">");
    }

    const World &world_;
    uint32_t rng_;
    int human_;
    int seats_;
    int turn_ = 0;
    int clues_ = kClues;
    int mistakes_ = 0;
    /// -1 until the stock empties, then counts the last turn per seat.
    int finalTurns_ = -1;
    std::string head_;
    std::vector<std::string> deck_;
    std::vector<std::string> chain_;
    std::vector<std::vector<std::string>> hands_;
    std::map<std::pair<int, int>, std::string> known_;
};

} // namespace

std::unique_ptr<Match> makeBlind(const World &w, uint32_t seed, int players, int humanSeat)
{
    return std::make_unique<BlindMatch>(w, seed, players, humanSeat);
}

} // namespace Kotoba::Proto
