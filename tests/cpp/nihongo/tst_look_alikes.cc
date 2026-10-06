/**
 * @file tst_look_alikes.cc
 * @brief Look-alike kanji for the card, from the downloaded corpus (spec 032
 *        T044; spec 011 D002, D003; SC-007).
 *
 * Needs the corpus's KanjiVG and KANJIDIC tables; skips, saying so,
 * without them.
 */

#include <cinttypes>
#include <cstdint>
#include <gtest/gtest.h>

#include "../dict_requirements.hh"

#include <nihongo/kanji_similarity.hh>
#include <settings/manager.hh>

#include <algorithm>
#include <chrono>
#include <string>

namespace
{
// UTF-8 as \x escapes (constitution, Line endings), the text beside each.
constexpr uint32_t kWait = 0x5F85;               // 待
constexpr uint32_t kHold = 0x6301;               // 持
constexpr uint32_t kSpecial = 0x7279;            // 特
const std::string kStepRadical = "\xE5\xBD\xB3"; // 彳
const std::string kHandRadical = "\xE6\x89\x8C"; // 扌

Nihongo::LookAlikes &pool()
{
    static Nihongo::LookAlikes lookAlikes;
    if (!lookAlikes.loaded())
    {
        (void)lookAlikes.load(Settings::getMainDatabasePath());
    }
    return lookAlikes;
}

bool has(const std::vector<Nihongo::LookAlike> &list, uint32_t cp)
{
    return std::any_of(list.begin(), list.end(), [cp](const Nihongo::LookAlike &l) { return l.codepoint == cp; });
}
} // namespace

TEST(LookAlikes, WaitHasHoldAndSpecial)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Kanji, KaiwaTest::Dict::KanjiVg);
    ASSERT_TRUE(pool().loaded());
    const auto list = pool().find(kWait);
    ASSERT_FALSE(list.empty());
    EXPECT_LE(list.size(), 8u);
    EXPECT_TRUE(has(list, kHold)) << "待 and 持 differ only in the radical";
    EXPECT_TRUE(has(list, kSpecial));
    for (std::size_t i = 1; i < list.size(); ++i)
    {
        EXPECT_GE(list[i - 1].score, list[i].score) << "most similar first";
    }
}

TEST(LookAlikes, DifferingPartsAreTheComponentsNotShared)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Kanji, KaiwaTest::Dict::KanjiVg);
    const auto list = pool().find(kWait);
    const auto hold = std::find_if(list.begin(), list.end(), [](const auto &l) { return l.codepoint == kHold; });
    ASSERT_NE(hold, list.end());
    // 待 has 彳 where 持 has 扌. KanjiVG nests 亻 inside 彳, so 待's side
    // lists both, the outer part first - the one the card names.
    ASSERT_FALSE(hold->onlyInTarget.empty());
    EXPECT_EQ(hold->onlyInTarget.front(), kStepRadical);
    EXPECT_EQ(hold->onlyInThis, std::vector<std::string>{kHandRadical});
    EXPECT_FALSE(hold->literal.empty());
}

TEST(LookAlikes, EveryJlptKanjiAnswersWithinATenthOfASecond)
{
    KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Kanji, KaiwaTest::Dict::KanjiVg);
    ASSERT_TRUE(pool().loaded());
    std::size_t asked = 0;
    int64_t slowest = 0;
    for (const auto &kanji : pool().pool())
    {
        if (pool().jlptLevel(kanji.codepoint) == 0)
        {
            continue;
        }
        const auto timed = [&kanji]() -> int64_t
        {
            const auto started = std::chrono::steady_clock::now();
            (void)pool().find(kanji.codepoint);
            return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started)
                .count();
        };
        // A lookup over the bound is timed again and judged by its fastest
        // run: one that is slow every time is slow, one that was slow once
        // was descheduled. A single 200 ms stall among 2165 lookups failed a
        // release check (0.70.52) and passed on every rerun.
        int64_t ms = timed();
        for (int32_t retry = 0; retry < 3 && ms >= 100; ++retry)
        {
            ms = (std::min)(ms, timed());
        }
        slowest = (std::max)(slowest, ms);
        ++asked;
    }
    EXPECT_GT(asked, 1500u) << "the JLPT kanji are about two thousand";
    EXPECT_LT(slowest, 100) << "SC-007: the list appears with the page";
    std::printf("LookAlikes: %zu JLPT kanji, slowest %" PRId64 " ms\n", asked, slowest);
}
