/**
 * @file tst_answers.cc
 * @brief The answer envelope of kaiwa_cli (spec 038 T002,
 * contracts/answers.md): the documented keys in the documented order, the
 * id only when the request had one, non-ASCII as it is, one line.
 */

#include <gtest/gtest.h>

#include "answers.hh"

#include <string>

using KaiwaCli::Json;

TEST(Answers, EnvelopeShape)
{
    // An answer with an id and a licence.
    const Json ok = KaiwaCli::answer(Json{{"lemma", "\xE6\x9D\xA5\xE3\x82\x8B"}}, std::optional<Json>{std::in_place, 7},
                                     &KaiwaCli::kJmdictLicence);
    const std::string okLine = KaiwaCli::toLine(ok);
    EXPECT_EQ(okLine.find("{\"v\":1,\"id\":7,\"ok\":true,\"result\":{\"lemma\":\"\xE6\x9D\xA5\xE3\x82\x8B\"},"), 0u)
        << okLine;
    EXPECT_NE(okLine.find("\"licence\":{\"name\":\"JMdict\""), std::string::npos) << okLine;
    EXPECT_EQ(okLine.find("\\u"), std::string::npos) << "non-ASCII must be written as it is";
    ASSERT_FALSE(okLine.empty());
    EXPECT_EQ(okLine.back(), '\n');
    EXPECT_EQ(okLine.find('\n'), okLine.size() - 1) << "one line";

    // An error without an id: no id key, no result, no licence.
    const Json bad = KaiwaCli::failure(KaiwaCli::ErrorCode::UnknownVerb, "Not a verb: try kaiwa_cli --help");
    const std::string badLine = KaiwaCli::toLine(bad);
    EXPECT_EQ(badLine,
              "{\"v\":1,\"ok\":false,\"error\":{\"code\":\"unknown_verb\",\"message\":\"Not a verb: try kaiwa_cli "
              "--help\"}}\n");

    // Invalid UTF-8 in a result is replaced, not thrown on.
    const Json broken = KaiwaCli::answer(Json{{"text", std::string("a\xFF"
                                                                   "b")}});
    EXPECT_NO_THROW((void)KaiwaCli::toLine(broken));

    // Every code has its documented name.
    EXPECT_EQ(KaiwaCli::codeName(KaiwaCli::ErrorCode::CorpusTooOld), "corpus_too_old");
    EXPECT_EQ(KaiwaCli::codeName(KaiwaCli::ErrorCode::MissingDictionary), "missing_dictionary");
    EXPECT_EQ(KaiwaCli::codeName(KaiwaCli::ErrorCode::Internal), "internal");
}
