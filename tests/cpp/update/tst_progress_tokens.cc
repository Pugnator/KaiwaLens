/**
 * @file tst_progress_tokens.cc
 * @brief The dictionary update reports progress as tokens, not sentences
 *        (spec 024, research R17 F11).
 *
 * A sentence built in the shared core can only ever be English; the screen
 * showing progress looks the token up in the learner's language instead.
 * These tests hold the token table to that: every token is a token, and
 * every token still has the English the log and the CLI print for it.
 * tools/check_lang.py holds the other end - a phrase for each token.
 */

#include <gtest/gtest.h>

#include <dicts/dict_mgmt.hpp>

#include <set>
#include <string>

TEST(ProgressTokens, EveryTokenIsATokenNotASentence)
{
    const auto tokens = DictManagement::progressTokens();
    ASSERT_FALSE(tokens.empty());
    std::set<std::string> seen;
    for (const auto &token : tokens)
    {
        EXPECT_EQ(token.find(' '), std::string::npos) << "'" << token << "' is a sentence, not a token";
        for (char c : token)
        {
            EXPECT_TRUE((c >= 'a' && c <= 'z') || c == '_' || c == '.') << "'" << token << "'";
        }
        EXPECT_TRUE(seen.insert(token).second) << "'" << token << "' appears twice";
    }
}

TEST(ProgressTokens, EveryTokenHasItsEnglishForTheLog)
{
    for (const auto &token : DictManagement::progressTokens())
    {
        const std::string english = DictManagement::describeProgress(token.c_str());
        EXPECT_FALSE(english.empty()) << token;
        EXPECT_NE(english, token) << "'" << token << "' has no English description";
    }
}

TEST(ProgressTokens, TheStepsReportedAreInTheTable)
{
    // The tokens a screen must know. If a step is renamed without the table,
    // describeProgress hands the token back unchanged, which this catches.
    for (const char *token :
         {"dict.jlpt", "dict.jmdict", "dict.tatoeba", "dict.tatoeba_audio", "dict.kanjidic", "dict.kanjivg",
          "dict.wordnet", "dict.unidic", "settings", "done", "cancelling", "cancelled"})
    {
        EXPECT_STRNE(DictManagement::describeProgress(token), token) << token;
    }
    EXPECT_STREQ(DictManagement::describeProgress("no.such_token"), "no.such_token");
}
