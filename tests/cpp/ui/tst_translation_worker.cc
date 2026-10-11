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

#include "kaiwalens.hh"
#include "../dict_requirements.hh"

#include "translation_worker.hh"
#include "kaiwa_snippet.hh"

#include <cinttypes>
#include <cstdint>
#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <optional>
#include <thread>

#if !defined(_WIN32)
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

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

TEST_F(ExactSentence, WorkerReturnsTheExactCorpusTranslation)
{
    std::string sentence, english;
    for (const auto id : search->example->random_translated_examples(32))
    {
        const auto text = search->example->tatoeba_example(id);
        const auto translations = search->example->tatoeba_translation_eng(id);
        if (!text.empty() && asSentence(text) == text && !translations.empty() && !translations.front().empty())
        {
            sentence = text;
            english = translations.front();
            break;
        }
    }
    ASSERT_FALSE(sentence.empty());
    // Duplicate sentence text may have several IDs: the worker uses the first
    // nonempty English translation in the exact lookup's ordered result.
    for (const auto id : search->example->translated_examples_exactly(sentence))
    {
        const auto translations = search->example->tatoeba_translation_eng(id);
        if (!translations.empty() && !translations.front().empty())
        {
            english = translations.front();
            break;
        }
    }
    shutdown();
    while (takeResult().has_value())
    {
    }
    bool ready = false;
    const auto startupUntil = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < startupUntil && !ready)
    {
        {
            auto handle = SnippetProcessor::get().lockSearch();
            ready = static_cast<bool>(handle);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    ASSERT_TRUE(ready) << "The application initializes its search connection asynchronously.";
    request(sentence);
    std::optional<Result> result;
    const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (std::chrono::steady_clock::now() < until && !result.has_value())
    {
        result = takeResult();
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    shutdown();
    ASSERT_TRUE(result.has_value());
    EXPECT_EQ(result->recognised, sentence);
    EXPECT_EQ(result->line.source, KaiwaUI::TranslationSourceKind::Corpus);
    EXPECT_EQ(result->line.text, english);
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
    std::printf("T041 unreachable translator: '%s' after %" PRId64 " ms\n", line.failure.c_str(),
                static_cast<int64_t>(ms));
}

// Sweep 2026-09-30, F12: the worker was detached and never stopped, so at
// exit it could still be reading the dictionaries while they closed.
// shutdown() stops it and returns only once it has ended; a request after
// that starts a new one. No corpus and no translator are needed: the lookup
// then finds nothing, quickly, and a result still comes back.
TEST(TranslationWorker, ShutdownJoinsTheWorkerAndALaterRequestStartsAnother)
{
    const auto waitForResult = []() -> std::optional<Result>
    {
        const auto until = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (std::chrono::steady_clock::now() < until)
        {
            if (auto result = takeResult())
            {
                return result;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        return std::nullopt;
    };

    shutdown(); // nothing started yet: returns at once
    request("\xE9\x9B\xA8");
    const auto first = waitForResult();
    ASSERT_TRUE(first.has_value()) << "the worker never answered";
    EXPECT_EQ(first->recognised, "\xE9\x9B\xA8");

    shutdown();
    shutdown(); // twice is harmless
    EXPECT_FALSE(takeResult().has_value());

    request("\xE9\x9B\xAA");
    const auto second = waitForResult();
    ASSERT_TRUE(second.has_value()) << "a request after shutdown() started no new worker";
    EXPECT_EQ(second->recognised, "\xE9\x9B\xAA");
    shutdown();
}

#if !defined(_WIN32)
// A translator that accepts the connection and never answers holds a
// request for its whole timeout. With the cancel flag set, it ends within
// about a second - which is what lets shutdown() join the worker at exit
// instead of waiting out a translator's eight seconds.
TEST(TranslationWorker, ACancelledRequestEndsWithoutWaitingOutItsTimeout)
{
    const int32_t listener = ::socket(AF_INET, SOCK_STREAM, 0);
    ASSERT_GE(listener, 0);
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = 0;
    ASSERT_EQ(::bind(listener, reinterpret_cast<sockaddr *>(&address), sizeof(address)), 0);
    ASSERT_EQ(::listen(listener, 1), 0);
    socklen_t length = sizeof(address);
    ASSERT_EQ(::getsockname(listener, reinterpret_cast<sockaddr *>(&address), &length), 0);
    const Translator silent{"Silent", "http://127.0.0.1:" + std::to_string(ntohs(address.sin_port)) + "/translate"};

    std::atomic<bool> cancel{false};
    Reply reply;
    const auto start = std::chrono::steady_clock::now();
    std::thread request([&] { reply = translate(silent, "\xE9\x9B\xA8", 20000, &cancel); });
    std::this_thread::sleep_for(std::chrono::milliseconds(300));
    cancel.store(true);
    request.join();
    const auto ms =
        std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - start).count();
    ::close(listener);

    EXPECT_FALSE(reply.reached);
    EXPECT_TRUE(reply.text.empty());
    EXPECT_LT(ms, 5000) << "the request ran on after it was cancelled";
    std::printf("cancelled translator request ended after %" PRId64 " ms\n", static_cast<int64_t>(ms));
}
#endif

} // namespace
