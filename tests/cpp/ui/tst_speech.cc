/**
 * @file tst_speech.cc
 * @brief Which voice speaks Japanese, and what is said when none can
 *        (spec 022, US5).
 *
 * The COM half needs a sound card and an installed language pack; the CHOICE
 * does not, and the choice is where a wrong answer would be silent - an
 * English voice reading kana sounds like something, so nothing would look
 * broken.
 */
#include "speech.hpp"

#include <gtest/gtest.h>

using KaiwaUI::Speech::noVoiceMessage;
using KaiwaUI::Speech::pickJapaneseVoice;
using KaiwaUI::Speech::synthesisedLabel;
using KaiwaUI::Speech::Voice;

TEST(Speech, PicksTheJapaneseVoice)
{
    const std::vector<Voice> installed{{"Microsoft David Desktop", "en-US"},
                                       {"Microsoft Haruka Desktop", "ja-JP"},
                                       {"Microsoft Irina Desktop", "ru-RU"}};
    const auto chosen = pickJapaneseVoice(installed);
    ASSERT_TRUE(chosen.has_value());
    EXPECT_EQ(chosen->name, "Microsoft Haruka Desktop");
}

TEST(Speech, NeverFallsBackToAnotherLanguage)
{
    // The measured state of the development machine on 2026-09-05: English
    // and Russian, no Japanese. An English voice reading kana is not a
    // degraded Japanese voice - it is a wrong answer said confidently, and
    // it would sound plausible enough that nobody would report it.
    const std::vector<Voice> installed{{"Microsoft David Desktop", "en-US"},
                                       {"Microsoft Zira Desktop", "en-US"},
                                       {"Microsoft Irina Desktop", "ru-RU"}};
    EXPECT_FALSE(pickJapaneseVoice(installed).has_value());
    EXPECT_FALSE(pickJapaneseVoice({}).has_value());
}

TEST(Speech, MatchesOnTheLanguageNotTheWholeTag)
{
    // The tag's shape belongs to the platform and to the voice's vendor:
    // ja-JP, ja_JP, plain ja, or a different case have all been seen in the
    // wild. The language subtag is the part that is actually stable.
    EXPECT_TRUE(pickJapaneseVoice({{"A", "ja"}}).has_value());
    EXPECT_TRUE(pickJapaneseVoice({{"B", "ja_JP"}}).has_value());
    EXPECT_TRUE(pickJapaneseVoice({{"C", "JA-JP"}}).has_value());
    // ...but a language that merely starts with the same letters is not it.
    EXPECT_FALSE(pickJapaneseVoice({{"D", "jav-ID"}}).has_value());
    EXPECT_FALSE(pickJapaneseVoice({{"E", ""}}).has_value());
}

TEST(Speech, TheAbsentVoiceMessageNamesTheFix)
{
    // Constitution IV: a message that only states a problem is unfinished.
    // "No Japanese voice" without the path to install one leaves the learner
    // with a dead control and no idea why.
    const std::string msg = noVoiceMessage();
    EXPECT_NE(msg.find("Japanese voice"), std::string::npos);
    EXPECT_NE(msg.find("Settings"), std::string::npos) << msg;
    EXPECT_NE(msg.find("Speech"), std::string::npos) << msg;
}

TEST(Speech, TheLabelDoesNotClaimToBeANativeSpeaker)
{
    // The learner is owed the difference between a recording and a
    // synthesiser; this is a reading aid, not a pronunciation model.
    const std::string label = synthesisedLabel();
    EXPECT_FALSE(label.empty());
    EXPECT_EQ(label.find("pronunciation"), std::string::npos) << label;
    EXPECT_EQ(label.find("native"), std::string::npos) << label;
}
