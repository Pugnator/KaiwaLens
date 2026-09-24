/**
 * @file tst_translation_worker.cc
 * @brief Finding the strip's translation (spec 022, US4: T038, T040, T041).
 *
 * The corpus half runs against the real example sentences and skips without
 * Tatoeba: an exact sentence finds its translation, and a near miss finds
 * nothing (research R4 - a close sentence's translation is not this line's).
 *
 * The translator half needs no translator. What a LibreTranslate request
 * looks like and how an answer is read are pure; and T041's check - a
 * configured translator that is not there - is a real request to a port on
 * this machine that nothing listens on.
 */

#include "kaiwalens.hpp"
#include "../dict_requirements.hpp"

#include "translation_worker.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace
{
using namespace KaiwaUI::Translation;

class ExactSentence : public ::testing::Test
{
  protected:
    void SetUp() override
    {
        KAIWA_SKIP_WITHOUT_DICTS(KaiwaTest::Dict::Tatoeba);
        search = std::make_unique<Search::DictSearch>();
    }
    Search::DictSearch::Ptr search;
};

TEST_F(ExactSentence, ASentenceInTheCorpusFindsItsTranslation)
{
    const auto ids = search->example->random_translated_examples(1);
    ASSERT_FALSE(ids.empty());
    const std::string sentence = search->example->tatoeba_example(ids.front());
    ASSERT_FALSE(sentence.empty());

    const auto found = search->example->translated_examples_exactly(sentence);
    EXPECT_NE(std::find(found.begin(), found.end(), ids.front()), found.end()) << sentence;
    EXPECT_FALSE(search->example->tatoeba_translation_eng(ids.front()).empty());
}

TEST_F(ExactSentence, ANearMissFindsNothing)
{
    const auto ids = search->example->random_translated_examples(1);
    ASSERT_FALSE(ids.empty());
    const std::string sentence = search->example->tatoeba_example(ids.front());
    // One character more is another sentence, whose meaning the corpus does
    // not have.
    EXPECT_TRUE(search->example->translated_examples_exactly(sentence + "\xE3\x82\x88").empty()); // よ
    EXPECT_TRUE(search->example->translated_examples_exactly("").empty());
}

TEST(TranslationWorker, OcrSpacingIsNotPartOfTheSentence)
{
    // 雨が 降った。 across two boxes, with an ideographic space inside.
    EXPECT_EQ(asSentence("\xE9\x9B\xA8\xE3\x81\x8C \xE9\x99\x8D\xE3\x81\xA3\n\xE3\x81\x9F\xE3\x80\x80\xE3\x80\x82"),
              "\xE9\x9B\xA8\xE3\x81\x8C\xE9\x99\x8D\xE3\x81\xA3\xE3\x81\x9F\xE3\x80\x82");
    // Other E3 80 xx characters stay: 、 is E3 80 81.
    EXPECT_EQ(asSentence("\xE3\x80\x81"), "\xE3\x80\x81");
}

TEST(TranslationWorker, TheRequestIsLibreTranslates)
{
    const auto body = nlohmann::json::parse(requestBody("\xE9\x9B\xA8"));
    EXPECT_EQ(body["q"], "\xE9\x9B\xA8");
    EXPECT_EQ(body["source"], "ja");
    EXPECT_EQ(body["target"], "en");
    EXPECT_EQ(body["format"], "text");
}

TEST(TranslationWorker, AnAnswerIsReadForItsTranslationOrItsError)
{
    const auto ok = parseReply(200, R"({"translatedText":"Rain."})");
    EXPECT_TRUE(ok.reached);
    EXPECT_EQ(ok.text, "Rain.");
    EXPECT_TRUE(ok.error.empty());

    const auto refused = parseReply(400, R"({"error":"Invalid request: missing q parameter"})");
    EXPECT_TRUE(refused.text.empty());
    EXPECT_EQ(refused.error, "Invalid request: missing q parameter");

    // Answered, but not as a translator: never empty, which would read as
    // "unreachable".
    EXPECT_EQ(parseReply(502, "<html>Bad gateway</html>").error, "HTTP 502");
    EXPECT_FALSE(parseReply(200, R"({"something":"else"})").error.empty());
    EXPECT_TRUE(parseReply(200, R"({"something":"else"})").text.empty());
}

// T041: a configured translator that is not there. The line names it, says
// it was unreachable, and shows no text from anywhere else.
TEST(TranslationWorker, AnUnreachableTranslatorIsNamedAndNothingIsSubstituted)
{
    const Translator nobody{"Nobody", "http://127.0.0.1:9/translate"};
    const auto start = std::chrono::steady_clock::now();
    const Reply reply = translate(nobody, "\xE9\x9B\xA8", 3000);
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    EXPECT_FALSE(reply.reached);
    EXPECT_TRUE(reply.text.empty());
    EXPECT_LE(ms, 3500) << "bounded by the timeout";

    const auto line = KaiwaUI::buildTranslationLine("", nobody.name, reply.text, reply.error, 0);
    EXPECT_EQ(line.source, KaiwaUI::TranslationSourceKind::None);
    EXPECT_TRUE(line.text.empty());
    EXPECT_NE(line.failure.find("Nobody"), std::string::npos) << line.failure;
    EXPECT_EQ(KaiwaUI::translationRowText(line), line.failure);
    std::printf("T041 unreachable translator: '%s' after %lld ms\n", line.failure.c_str(), static_cast<long long>(ms));
}

} // namespace
