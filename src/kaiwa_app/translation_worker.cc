/**
 * @file translation_worker.cc
 * @brief The strip's translation lookup, on one worker thread.
 */

#include "translation_worker.hpp"

#include "kaiwa_snippet.hpp"
#include "logger/log.hpp"
#include "settings/manager.hpp"

#include <curl/curl.h>
#include <nlohmann/json.hpp>

#include <condition_variable>
#include <ctime>
#include <mutex>
#include <thread>

namespace KaiwaUI::Translation
{

Translator configuredTranslator()
{
    const auto &settings = Settings::SettingsManager::get();
    Translator t;
    t.endpoint = settings.getString("strip.translator.endpoint", "");
    if (!t.endpoint.empty())
    {
        t.name = settings.getString("strip.translator.name", "");
        if (t.name.empty())
        {
            t.name = t.endpoint;
        }
    }
    return t;
}

std::string requestBody(const std::string &text)
{
    // Replace, not throw: recognised text can hold a broken UTF-8 sequence,
    // and dump() would throw on it in the translation thread.
    return nlohmann::json{{"q", text}, {"source", "ja"}, {"target", "en"}, {"format", "text"}}.dump(
        -1, ' ', false, nlohmann::json::error_handler_t::replace);
}

Reply parseReply(long status, const std::string &body)
{
    Reply reply;
    reply.reached = true;
    const auto json = nlohmann::json::parse(body, nullptr, false);
    const bool isObject = !json.is_discarded() && json.is_object();
    if (isObject && json.contains("error") && json["error"].is_string())
    {
        reply.error = json["error"].get<std::string>();
    }
    if (status >= 200 && status < 300 && isObject && json.contains("translatedText") &&
        json["translatedText"].is_string())
    {
        reply.text = json["translatedText"].get<std::string>();
    }
    if (reply.text.empty() && reply.error.empty())
    {
        // It answered, with something that is not a translation. Say what,
        // in its terms; an empty error would read as "unreachable".
        reply.error =
            status >= 200 && status < 300 ? "no translatedText in the reply" : "HTTP " + std::to_string(status);
    }
    return reply;
}

namespace
{
size_t collect(void *data, size_t size, size_t count, std::string *out)
{
    out->append(static_cast<const char *>(data), size * count);
    return size * count;
}
} // namespace

Reply translate(const Translator &translator, const std::string &text, int timeoutMs)
{
    Reply reply;
    CURL *curl = curl_easy_init();
    if (!curl)
    {
        return reply;
    }
    const std::string body = requestBody(text);
    std::string answer;
    curl_slist *headers = curl_slist_append(nullptr, "Content-Type: application/json");
    curl_easy_setopt(curl, CURLOPT_URL, translator.endpoint.c_str());
    curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, collect);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &answer);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, static_cast<long>(timeoutMs));
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, static_cast<long>(timeoutMs));
    curl_easy_setopt(curl, CURLOPT_NOSIGNAL, 1L);
    const CURLcode res = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    if (res != CURLE_OK)
    {
        LOG_DEBUG("Strip: translator '{}' unreachable: {}\n", translator.name, curl_easy_strerror(res));
        return reply;
    }
    return parseReply(status, answer);
}

std::string asSentence(const std::string &recognised)
{
    std::string out;
    out.reserve(recognised.size());
    for (std::size_t i = 0; i < recognised.size(); ++i)
    {
        const unsigned char c = static_cast<unsigned char>(recognised[i]);
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
        {
            continue;
        }
        // U+3000, the ideographic space: E3 80 80.
        if (c == 0xE3 && i + 2 < recognised.size() && static_cast<unsigned char>(recognised[i + 1]) == 0x80 &&
            static_cast<unsigned char>(recognised[i + 2]) == 0x80)
        {
            i += 2;
            continue;
        }
        out += recognised[i];
    }
    return out;
}

namespace
{
/// Heap-held and never freed, like the thread that uses it: a lookup in
/// flight at exit must not find its mutex destroyed.
struct State
{
    std::mutex mutex;
    std::condition_variable wake;
    std::optional<std::string> next;
    std::optional<Result> done;
    bool started = false;
};
State &state()
{
    static State *s = new State;
    return *s;
}

std::string corpusTranslation(const std::string &sentence)
{
    auto search = SnippetProcessor::get().lockSearch();
    if (!search || !search->example || sentence.empty())
    {
        return {};
    }
    for (const uint32_t id : search->example->translated_examples_exactly(sentence))
    {
        const auto english = search->example->tatoeba_translation_eng(id);
        if (!english.empty() && !english.front().empty())
        {
            return english.front();
        }
    }
    return {};
}

Result lookUp(const std::string &recognised)
{
    const std::string corpus = corpusTranslation(asSentence(recognised));
    const Translator translator = configuredTranslator();
    Reply reply;
    // The corpus wins, so a translator is not asked for a line the corpus
    // already has - and one not configured is never asked at all.
    if (corpus.empty() && !translator.endpoint.empty())
    {
        reply = translate(translator, recognised);
    }
    return {recognised, buildTranslationLine(corpus, translator.endpoint.empty() ? std::string() : translator.name,
                                             reply.text, reply.error, std::time(nullptr))};
}

void work()
{
    State &s = state();
    for (;;)
    {
        std::string recognised;
        {
            std::unique_lock lock(s.mutex);
            // The loop wait(lock, pred) is, spelled out so the read below
            // sits visibly under its test.
            while (!s.next.has_value())
            {
                s.wake.wait(lock); //-V1089
            }
            recognised = std::move(*s.next);
            s.next.reset();
        }
        Result result;
        try
        {
            result = lookUp(recognised);
        }
        catch (const std::exception &e)
        {
            // This line goes without a translation; the next one is looked
            // up as usual (owner, 2026-09-28: no crash for a learner).
            LOG_ERROR("Strip translation of '{}' failed: {}\n", recognised, e.what());
            result = Result{recognised, TranslationLine{}};
        }
        std::scoped_lock lock(s.mutex);
        s.done = std::move(result);
    }
}
} // namespace

void request(const std::string &recognised)
{
    State &s = state();
    {
        std::scoped_lock lock(s.mutex);
        s.next = recognised;
        if (!s.started)
        {
            s.started = true;
            std::thread(work).detach();
        }
    }
    s.wake.notify_one();
}

std::optional<Result> takeResult()
{
    State &s = state();
    std::scoped_lock lock(s.mutex);
    std::optional<Result> result;
    result.swap(s.done);
    return result;
}

} // namespace KaiwaUI::Translation
