/**
 * @file tst_tokenizer_bidir.cc
 * @brief Particle-awareness (D003) and bidirectional matching (D001) tests.
 */

#include <gtest/gtest.h>

#include "mock_dict.hh"
#include "nihongo/tokenizer.hh"

using Tokenizer::MaxMatchTokenizer;
using Tokenizer::Options;

// B1 (D003) — particle-aware split of a trailing particle
TEST(TokenizerParticle, SplitsTrailingParticle)
{
    MockDict dict{U"京都", U"は", U"京都は"};
    Options opts;
    opts.particle_aware = true; //-V1048
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("京都は");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "京都");
    EXPECT_EQ(t[1].text, "は");
}

// The particle set is lexicon/particles.lua's (spec 030, Phase 8): a second
// particle of the table, を (wo), splits like は (wa) does.
TEST(TokenizerParticle, SplitsAnotherParticleOfTheTable)
{
    MockDict dict{U"本", U"を", U"本を"}; // hon, wo, hon-wo
    Options opts;
    opts.particle_aware = true; //-V1048
    MaxMatchTokenizer tk(dict, opts);
    const auto words = tk.words("\xe6\x9c\xac\xe3\x82\x92");
    ASSERT_EQ(words.size(), 2u);
    EXPECT_EQ(words[0], "\xe6\x9c\xac");
    EXPECT_EQ(words[1], "\xe3\x82\x92");
}

// B1 control — without particle awareness the compound wins
TEST(TokenizerParticle, ParticleUnawareMergesCompound)
{
    MockDict dict{U"京都", U"は", U"京都は"};
    Options opts;
    opts.particle_aware = false;
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("京都は");
    ASSERT_EQ(t.size(), 1u);
    EXPECT_EQ(t[0].text, "京都は");
}

// B2 (D001) — bidirectional picks the segmentation with fewer unknowns
TEST(TokenizerBidirectional, PrefersFewerUnknowns)
{
    MockDict dict{U"あ", U"いう", U"あい"};
    Options opts;
    opts.bidirectional = true;
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("あいう");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "あ");
    EXPECT_EQ(t[1].text, "いう");
    EXPECT_TRUE(t[0].known);
    EXPECT_TRUE(t[1].known);
}

// B2 control — forward-only greedily takes あい then leaves う unknown
TEST(TokenizerBidirectional, ForwardModeControl)
{
    MockDict dict{U"あ", U"いう", U"あい"};
    Options opts;
    opts.bidirectional = false; //-V1048
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("あいう");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "あい");
    EXPECT_FALSE(t[1].known);
}

namespace
{
// Mock dictionary where あい is rare (10) and いう is common (100).
class FreqMockDict : public Tokenizer::ITokenizerDict
{
  public:
    bool contains(std::u32string_view w) const override
    {
        return w == U"あい" || w == U"いう";
    }
    std::optional<std::uint32_t> lookupId(std::u32string_view w) const override
    {
        return contains(w) ? std::optional<std::uint32_t>(1) : std::nullopt;
    }
    std::uint32_t frequency(std::u32string_view w) const override
    {
        if (w == U"あい")
        {
            return 10;
        }
        if (w == U"いう")
        {
            return 100;
        }
        return 0;
    }
};
} // namespace

// D002 — frequency weighting prefers the higher-frequency segmentation on a tie.
TEST(TokenizerFrequency, PrefersHigherFrequencySegmentation)
{
    FreqMockDict dict;
    Options opts;
    opts.frequency_weighted = true;
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("あいう");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "あ");   // unknown singleton
    EXPECT_EQ(t[1].text, "いう"); // common word wins over rare あい
    EXPECT_TRUE(t[1].known);
}

// D002 control — without the flag, greedy forward matching keeps あい.
TEST(TokenizerFrequency, WithoutFlagKeepsForward)
{
    FreqMockDict dict;
    Options opts; // frequency_weighted = false
    MaxMatchTokenizer tk(dict, opts);
    auto t = tk.tokenize("あいう");
    ASSERT_EQ(t.size(), 2u);
    EXPECT_EQ(t[0].text, "あい");
    EXPECT_FALSE(t[1].known);
}
