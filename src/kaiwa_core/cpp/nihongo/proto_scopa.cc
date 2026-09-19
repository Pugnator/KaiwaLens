/// @file proto_scopa.cc
/// @brief P01 Kanji Scopa — capture from a shared layout; a failed play joins it.
///
/// GAME_RESEARCH/PROTOTYPES/PROTOTYPE_01.md is the rules paper. The layout is
/// 16, not Scopa's 4, and that is not a preference: at layout 4 the simulation
/// found 78% of turns contain no decision (PAPER_PLAYTEST.md §P01).

#include "nihongo/proto_lab.hpp"

#include <algorithm>
#include <sstream>

namespace Kotoba::Proto
{
namespace
{

constexpr int kHand = 4;
constexpr int kLayout = 16;

struct Capture
{
    int handIdx = -1;
    int layoutIdx = -1;
    std::string left, right; ///< the compound, in word order
};

class ScopaMatch final : public Match
{
  public:
    ScopaMatch(const World &w, uint32_t seed, int players, int humanSeat)
        : world_(w), rng_(seed ? seed : 1u), human_(humanSeat), seats_(players)
    {
        deck_ = w.kanji;
        // Fisher-Yates on the shared xorshift, so a seed reproduces a deal.
        for (std::size_t i = deck_.size(); i > 1; --i)
        {
            const std::size_t j = Jukugo::nextRand32(rng_) % i;
            std::swap(deck_[i - 1], deck_[j]);
        }
        hands_.assign(static_cast<std::size_t>(seats_), {});
        piles_.assign(static_cast<std::size_t>(seats_), {});
        for (int s = 0; s < seats_; ++s)
        {
            for (int i = 0; i < kHand; ++i)
            {
                draw(hands_[static_cast<std::size_t>(s)]);
            }
        }
        for (int i = 0; i < kLayout; ++i)
        {
            draw(layout_);
        }
    }

    std::string rules() const override
    {
        return "P01 Kanji Scopa\n"
               "  play <word>            name the compound (one of its kanji must be in\n"
               "                         your hand, the other on the layout). The ORDER you\n"
               "                         name is the claim you are making.\n"
               "  play <mine> <layout>   the same move as two cards; either order may be\n"
               "                         the word, so this asks less of you\n"
               "  trail <kanji>          give a card to the layout\n"
               "A wrong word trails your card anyway. Everyone spends one card per turn;\n"
               "when all hands are empty the stock deals again.\n"
               "Most captured cards wins.";
    }

    std::string render() const override
    {
        std::ostringstream o;
        o << "layout (" << layout_.size() << "):";
        for (std::size_t i = 0; i < layout_.size(); ++i)
        {
            o << ' ' << layout_[i];
        }
        o << "\n";
        for (int s = 0; s < seats_; ++s)
        {
            o << (s == human_ ? "you " : "cpu ") << s << "  captured " << piles_[static_cast<std::size_t>(s)].size();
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
                o << "   hand: " << hands_[static_cast<std::size_t>(s)].size() << " cards";
            }
            o << "\n";
        }
        o << "stock " << deck_.size() << "   to act: seat " << turn_;
        return o.str();
    }

    bool command(const std::string &line, std::string &out) override
    {
        std::istringstream in(line);
        std::string verb, a, b;
        in >> verb >> a >> b;
        // b stays empty for the one-argument "play <word>" form.
        std::string claimed; ///< set when the player named a direction
        auto &hand = hands_[static_cast<std::size_t>(turn_)];

        if (verb == "trail")
        {
            const int hi = indexOf(hand, a);
            if (hi < 0)
            {
                out = "you do not hold " + a;
                return false;
            }
            doTrail(hi);
            out = "trailed " + a;
            advance();
            return true;
        }
        if (verb != "play")
        {
            out = "commands: play <word> | play <your-kanji> <layout-kanji> | trail <kanji>";
            return false;
        }

        // "play 山家" — the player names the WORD, which is what anyone
        // actually wants to type and is also the stronger move to be asked
        // for: naming the compound is a claim about the language, where
        // naming two cards is a claim about the table. The two-argument form
        // still works because it is unambiguous when both halves are the same
        // kanji, and because it is what the bots emit.
        if (b.empty())
        {
            const auto parts = splitCompound(a);
            if (parts.first.empty())
            {
                out = "name a two-kanji word, or give your card and the layout card separately";
                return false;
            }
            const bool firstInHand = indexOf(hand, parts.first) >= 0 && indexOf(layout_, parts.second) >= 0;
            const bool secondInHand = indexOf(hand, parts.second) >= 0 && indexOf(layout_, parts.first) >= 0;
            if (!firstInHand && !secondInHand)
            {
                // Say which half is the problem: "you do not hold 山家" was
                // the first thing a player hit, and it named a card nobody
                // has rather than the half that is missing.
                const std::string missing = indexOf(hand, parts.first) < 0 && indexOf(hand, parts.second) < 0
                                                ? "neither half of " + a + " is in your hand"
                                                : "the other half of " + a + " is not on the layout";
                out = missing;
                return false;
            }
            // The player said which kanji comes first, so only that reading of
            // the pair is being claimed. Accepting the reverse would hand them
            // a capture for a word they did not name - and the direction is
            // the knowledge here: 山家 is a word, 家山 is not.
            //
            // The claim is the string as TYPED. Rebuilding it from the halves
            // after swapping them into (my card, layout card) order reverses
            // it whenever the player's card is the second kanji, which scored
            // a correct 海流 as the non-word 流海.
            claimed = a;
            a = firstInHand ? parts.first : parts.second;
            b = firstInHand ? parts.second : parts.first;
        }

        const int hi = indexOf(hand, a);
        if (hi < 0)
        {
            out = "you do not hold " + a;
            return false;
        }
        const int li = indexOf(layout_, b);
        if (li < 0)
        {
            out = b + " is not on the layout";
            return false;
        }

        // Either order is a legal ATTEMPT from the two-card form; naming the
        // word narrows it to the one order the player claimed.
        const Jukugo::Edge *ab = world_.word(a, b);
        const Jukugo::Edge *ba = world_.word(b, a);
        const Jukugo::Edge *hit = nullptr;
        if (!claimed.empty())
        {
            hit = (ab && ab->surface == claimed) ? ab : ((ba && ba->surface == claimed) ? ba : nullptr);
        }
        else
        {
            hit = ab ? ab : ba;
        }
        if (hit == nullptr)
        {
            // The teaching branch. Say what is true, then apply the penalty:
            // the card joins the layout, where the opponent can use it.
            const Jukugo::Edge *other = ab ? ab : ba;
            if (!claimed.empty() && other != nullptr)
            {
                // The pair was right and the order was not. That is worth
                // saying exactly, because it is the whole lesson.
                out = claimed + " is not a word here, but " + other->surface + " is";
                if (!other->reading.empty())
                {
                    out += " (" + other->reading + (other->meaning.empty() ? "" : ", " + other->meaning) + ")";
                }
                out += " - " + a + " trails.";
            }
            else
            {
                out = "neither " + a + b + " nor " + b + a + " is a word here - " + a + " trails.";
            }
            doTrail(hi);
            advance();
            return true;
        }

        auto &pile = piles_[static_cast<std::size_t>(turn_)];
        pile.push_back(layout_[static_cast<std::size_t>(li)]);
        pile.push_back(hand[static_cast<std::size_t>(hi)]);
        layout_.erase(layout_.begin() + li);
        hand.erase(hand.begin() + hi);
        out = "captured " + hit->surface;
        if (!hit->reading.empty() || !hit->meaning.empty())
        {
            out += "  (" + hit->reading + (hit->meaning.empty() ? "" : ", " + hit->meaning) + ")";
        }
        advance();
        return true;
    }

    std::string botCommand(int seat) const override
    {
        const auto caps = capturesFor(seat);
        if (!caps.empty())
        {
            // Prefer the capture that leaves the layout least useful to the
            // next seat. Not a strong bot, but not a random one either.
            // Not caps.front(): identical greedy bots that always take the
            // first capture make the seat that acts first win almost every
            // game, which measures the bot rather than the design.
            const Capture &c = caps[Jukugo::nextRand32(rng_) % caps.size()];
            return "play " + hands_[static_cast<std::size_t>(seat)][static_cast<std::size_t>(c.handIdx)] + " " +
                   layout_[static_cast<std::size_t>(c.layoutIdx)];
        }
        const auto &hand = hands_[static_cast<std::size_t>(seat)];
        if (hand.empty())
        {
            return "";
        }
        // Trail the card with the fewest edges into the layout's future.
        std::size_t best = 0;
        int bestDeg = 1 << 30;
        for (std::size_t i = 0; i < hand.size(); ++i)
        {
            const int d = world_.graph.degree(hand[i]);
            if (d < bestDeg)
            {
                bestDeg = d;
                best = i;
            }
        }
        return "trail " + hand[best];
    }

    int legalCount() const override
    {
        return static_cast<int>(capturesFor(turn_).size());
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
        o << "final:";
        for (int s = 0; s < seats_; ++s)
        {
            o << "  seat " << s << " " << piles_[static_cast<std::size_t>(s)].size();
        }
        return o.str();
    }

    /// Captured cards, one point each.
    ///
    /// RESOLVED, by a human playing one game. The turn-order advantage this
    /// used to carry (s0 272-1 at two seats) was not turn order at all - it
    /// was the refill rule in doTrail. See the note there.
    std::vector<int> scores() const override
    {
        std::vector<int> v;
        for (const auto &p : piles_)
        {
            v.push_back(static_cast<int>(p.size()));
        }
        return v;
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

    /// Put a card on the layout. No refill - see the note in doTrail's body.
    ///
    /// This used to refill the hand, and only on a trail ("a good turn costs
    /// you options"). A human found what that actually does within one game:
    /// capturing spends a card with no replacement while trailing tops you
    /// back up, so the player who captures runs out of cards and is SKIPPED
    /// while the player who trails keeps playing. In the reported game the CPU
    /// sat at zero cards for the rest of the match. Capturing - the point of
    /// the game - was the move that took you out of it, and it is very
    /// probably what the 272-to-1 self-play result was measuring.
    void doTrail(int handIdx)
    {
        auto &hand = hands_[static_cast<std::size_t>(turn_)];
        layout_.push_back(hand[static_cast<std::size_t>(handIdx)]);
        hand.erase(hand.begin() + handIdx);
        // No mid-hand refill. Everyone spends exactly one card per turn and
        // the hands empty together, which is how the fishing family keeps
        // seats symmetrical; the stock comes back as a redeal in advance().
    }

    void advance()
    {
        // Every hand empty and stock left: redeal, as the fishing family does.
        // Without this a match is eight turns long — captures take two cards
        // out of play and do not refill, so hands drain almost at once
        // (self-play measured a mean of 8.1 turns before this existed).
        if (std::all_of(hands_.begin(), hands_.end(), [](const auto &h) { return h.empty(); }) && !deck_.empty())
        {
            for (int s = 0; s < seats_; ++s)
            {
                for (int i = 0; i < kHand && !deck_.empty(); ++i)
                {
                    draw(hands_[static_cast<std::size_t>(s)]);
                }
            }
            // The lead moves on. Whoever plays first meets a full layout and
            // takes the best of it, and with a fixed lead that compounds every
            // redeal: self-play had seat 0 winning 295 of 300.
            lead_ = (lead_ + 1) % seats_;
            turn_ = lead_;
            return;
        }
        for (int i = 0; i < seats_; ++i)
        {
            turn_ = (turn_ + 1) % seats_;
            if (!hands_[static_cast<std::size_t>(turn_)].empty())
            {
                return;
            }
        }
    }

    static int indexOf(const std::vector<std::string> &v, const std::string &s)
    {
        const auto it = std::find(v.begin(), v.end(), s);
        return it == v.end() ? -1 : static_cast<int>(std::distance(v.begin(), it));
    }

    std::vector<Capture> capturesFor(int seat) const
    {
        std::vector<Capture> out;
        const auto &hand = hands_[static_cast<std::size_t>(seat)];
        for (std::size_t i = 0; i < hand.size(); ++i)
        {
            for (std::size_t j = 0; j < layout_.size(); ++j)
            {
                if (world_.word(hand[i], layout_[j]) || world_.word(layout_[j], hand[i]))
                {
                    out.push_back({static_cast<int>(i), static_cast<int>(j), hand[i], layout_[j]});
                }
            }
        }
        return out;
    }

    const World &world_;
    mutable uint32_t rng_;
    int human_;
    int seats_;
    int turn_ = 0;
    int lead_ = 0;
    std::vector<std::string> deck_;
    std::vector<std::string> layout_;
    std::vector<std::vector<std::string>> hands_;
    std::vector<std::vector<std::string>> piles_;
};

} // namespace

std::unique_ptr<Match> makeScopa(const World &w, uint32_t seed, int players, int humanSeat)
{
    return std::make_unique<ScopaMatch>(w, seed, players, humanSeat);
}

} // namespace Kotoba::Proto
