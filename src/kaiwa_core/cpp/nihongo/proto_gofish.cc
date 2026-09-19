/// @file proto_gofish.cc
/// @brief P02 Kanji Go Fish — the ask names the compound, so it is a claim.
///
/// PROTOTYPE_02.md. The rule that matters: you ask by naming the WORD, which
/// tells the table which half of it you hold. Building Blocks (UNC-14) singles
/// Go Fish out as the non-trivia use of questions — "both information and
/// demands for resources".

#include "nihongo/proto_lab.hpp"

#include <algorithm>
#include <sstream>

namespace Kotoba::Proto
{
namespace
{

constexpr int kHand = 5;

class GoFishMatch final : public Match
{
  public:
    GoFishMatch(const World &w, uint32_t seed, int players, int humanSeat)
        : world_(w), rng_(seed ? seed : 1u), human_(humanSeat), seats_(players)
    {
        deck_ = w.kanji;
        for (std::size_t i = deck_.size(); i > 1; --i)
        {
            std::swap(deck_[i - 1], deck_[Jukugo::nextRand32(rng_) % i]);
        }
        hands_.assign(static_cast<std::size_t>(seats_), {});
        made_.assign(static_cast<std::size_t>(seats_), {});
        for (int s = 0; s < seats_; ++s)
        {
            for (int i = 0; i < kHand; ++i)
            {
                draw(hands_[static_cast<std::size_t>(s)]);
            }
        }
    }

    std::string rules() const override
    {
        return "P02 Kanji Go Fish\n"
               "  ask <seat> <AB>    ask that seat for the half of AB you do NOT hold\n"
               "You must already hold one kanji of AB, and AB must be a real word.\n"
               "Right word + they have it  -> you take it, lay AB down, ask again.\n"
               "Right word, they do not    -> you draw one, turn ends.\n"
               "Wrong word                 -> you GIVE them your kanji, turn ends.\n"
               "Most compounds laid down wins.";
    }

    std::string render() const override
    {
        std::ostringstream o;
        for (int s = 0; s < seats_; ++s)
        {
            o << (s == human_ ? "you " : "cpu ") << s << "  made " << made_[static_cast<std::size_t>(s)].size();
            if (s == human_ || human_ < 0)
            {
                o << "   hand:";
                for (const auto &c : hands_[static_cast<std::size_t>(s)])
                {
                    o << ' ' << c;
                }
            }
            else
            {
                o << "   hand: " << hands_[static_cast<std::size_t>(s)].size();
            }
            if (!made_[static_cast<std::size_t>(s)].empty())
            {
                o << "   [";
                for (const auto &m : made_[static_cast<std::size_t>(s)])
                {
                    o << m << ' ';
                }
                o << "]";
            }
            o << "\n";
        }
        o << "stock " << deck_.size() << "   to act: seat " << turn_;
        if (!log_.empty())
        {
            o << "\nlast asks: " << log_;
        }
        return o.str();
    }

    bool command(const std::string &line, std::string &out) override
    {
        std::istringstream in(line);
        std::string verb;
        int target = -1;
        std::string word;
        in >> verb >> target >> word;
        if (verb != "ask")
        {
            out = "commands: ask <seat> <AB>";
            return false;
        }
        if (target < 0 || target >= seats_ || target == turn_)
        {
            out = "no such seat to ask";
            return false;
        }
        const auto parts = two(word);
        if (parts.first.empty())
        {
            out = "name a two-kanji word";
            return false;
        }
        auto &hand = hands_[static_cast<std::size_t>(turn_)];
        const bool holdsLeft = has(hand, parts.first);
        const bool holdsRight = has(hand, parts.second);
        if (holdsLeft == holdsRight)
        {
            out = holdsLeft ? "you hold both halves - ask for something you need" : "you hold neither half of " + word;
            return false;
        }
        const std::string want = holdsLeft ? parts.second : parts.first;
        const std::string mine = holdsLeft ? parts.first : parts.second;

        const Jukugo::Edge *e = world_.word(parts.first, parts.second);
        if (e == nullptr)
        {
            // Wrong word: the penalty is material and public, and the truth is
            // printed. This is the cognitive-conflict branch (L4).
            out = word + " is not a word here - " + mine + " goes to seat " + std::to_string(target) + ".";
            move(hand, hands_[static_cast<std::size_t>(target)], mine);
            note(std::to_string(turn_) + "?" + word + "=X");
            ++barren_;
            advance();
            return true;
        }

        auto &theirs = hands_[static_cast<std::size_t>(target)];
        note(std::to_string(turn_) + "?" + word);
        if (has(theirs, want))
        {
            move(theirs, hand, want);
            // Lay the pair down.
            erase(hand, parts.first);
            erase(hand, parts.second);
            made_[static_cast<std::size_t>(turn_)].push_back(e->surface);
            out = "got " + want + " - " + e->surface;
            if (!e->reading.empty())
            {
                out += " (" + e->reading + (e->meaning.empty() ? "" : ", " + e->meaning) + ")";
            }
            out += ". Ask again.";
            barren_ = 0;
            if (hand.empty())
            {
                draw(hand);
            }
            return true; // same seat acts again
        }
        out = "seat " + std::to_string(target) + " has no " + want + " - go fish.";
        draw(hand);
        ++barren_;
        advance();
        return true;
    }

    std::string botCommand(int seat) const override
    {
        const auto opts = asksFor(seat);
        if (opts.empty())
        {
            return "";
        }
        return opts[Jukugo::nextRand32(const_cast<uint32_t &>(rng_)) % opts.size()];
    }

    int legalCount() const override
    {
        return static_cast<int>(asksFor(turn_).size());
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
        if (std::any_of(hands_.begin(), hands_.end(), [](const auto &h) { return h.empty(); }) && deck_.empty())
        {
            return true;
        }
        // The stock is gone and nobody has laid a compound down in a full
        // round: the remaining cards cannot combine, so the table is spinning.
        // Self-play found this as a 3,904-turn "game" before the rule existed.
        return deck_.empty() && barren_ >= seats_ * 2;
    }
    std::string result() const override
    {
        std::ostringstream o;
        o << "final:";
        for (int s = 0; s < seats_; ++s)
        {
            o << "  seat " << s << " " << made_[static_cast<std::size_t>(s)].size();
        }
        return o.str();
    }
    std::vector<int> scores() const override
    {
        std::vector<int> v;
        for (const auto &m : made_)
        {
            v.push_back(static_cast<int>(m.size()));
        }
        return v;
    }

  private:
    static std::pair<std::string, std::string> two(const std::string &s)
    {
        // Two CJK code points, UTF-8. Anything else is not a compound.
        std::vector<std::string> cps;
        for (std::size_t i = 0; i < s.size();)
        {
            const auto c = static_cast<unsigned char>(s[i]);
            const std::size_t n = c < 0x80 ? 1 : (c < 0xE0 ? 2 : (c < 0xF0 ? 3 : 4));
            cps.push_back(s.substr(i, n));
            i += n;
        }
        if (cps.size() != 2)
        {
            return {};
        }
        return {cps[0], cps[1]};
    }
    static bool has(const std::vector<std::string> &v, const std::string &s)
    {
        return std::find(v.begin(), v.end(), s) != v.end();
    }
    static void erase(std::vector<std::string> &v, const std::string &s)
    {
        const auto it = std::find(v.begin(), v.end(), s);
        if (it != v.end())
        {
            v.erase(it);
        }
    }
    static void move(std::vector<std::string> &from, std::vector<std::string> &to, const std::string &s)
    {
        erase(from, s);
        to.push_back(s);
    }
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
        for (int i = 0; i < seats_; ++i)
        {
            turn_ = (turn_ + 1) % seats_;
            if (!hands_[static_cast<std::size_t>(turn_)].empty() || !deck_.empty())
            {
                return;
            }
        }
    }
    void note(const std::string &s)
    {
        log_ = (log_.size() > 60 ? std::string() : log_) + s + " ";
    }

    /// Every ask this seat could make that names a REAL word. The bot is
    /// deliberately honest; a bot that guesses wrong words would flood the
    /// self-play statistics with the penalty branch.
    std::vector<std::string> asksFor(int seat) const
    {
        std::vector<std::string> out;
        const auto &hand = hands_[static_cast<std::size_t>(seat)];
        for (const auto &mine : hand)
        {
            auto addAll = [&](const std::vector<std::string> &others, bool mineIsLeft)
            {
                for (const auto &o : others)
                {
                    if (has(hand, o))
                    {
                        continue;
                    }
                    for (int t = 0; t < seats_; ++t)
                    {
                        if (t == seat || hands_[static_cast<std::size_t>(t)].empty())
                        {
                            continue;
                        }
                        out.push_back("ask " + std::to_string(t) + " " + (mineIsLeft ? mine + o : o + mine));
                    }
                }
            };
            const auto r = world_.graph.rightOf.find(mine);
            if (r != world_.graph.rightOf.end())
            {
                addAll(r->second, true);
            }
            const auto l = world_.graph.leftOf.find(mine);
            if (l != world_.graph.leftOf.end())
            {
                addAll(l->second, false);
            }
        }
        return out;
    }

    const World &world_;
    mutable uint32_t rng_;
    int human_;
    int seats_;
    int turn_ = 0;
    std::vector<std::string> deck_;
    std::vector<std::vector<std::string>> hands_;
    std::vector<std::vector<std::string>> made_;
    std::string log_;
    /// Consecutive turns that laid no compound down, for the end condition.
    int barren_ = 0;
};

} // namespace

std::unique_ptr<Match> makeGoFish(const World &w, uint32_t seed, int players, int humanSeat)
{
    return std::make_unique<GoFishMatch>(w, seed, players, humanSeat);
}

} // namespace Kotoba::Proto
