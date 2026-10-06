/**
 * @file serve.cc
 * @brief kaiwa_cli serve (spec 038). See serve.hh.
 */

#include "serve.hh"

#include "answers.hh"
#include "lines.hh"
#include "verbs.hh"

#include "dicts/published_corpus.hh"
#include "metrics/profiler.hh"
#include "settings/manager.hh"

#include <cstdint>
#include <chrono>
#include <cmath>
#include <format>
#include <optional>
#include <ostream>
#include <string>
#include <string_view>

namespace KaiwaCli
{
namespace
{
/// What `{"do": "version"}` answers (contracts/protocol.md): the engine's
/// version, the corpus's when it was recorded, and the answers' schema.
Json versionResult()
{
    Json result = {{"engine", KAIWA_VERSION}};
    if (const std::string corpus = DictManagement::installedCorpusVersion(Settings::getMainDatabasePath());
        !corpus.empty())
    {
        result["corpus"] = corpus;
    }
    result["schema"] = kSchemaVersion;
    return result;
}

std::string verbNames()
{
    std::string names;
    for (const auto &verb : verbs())
    {
        names += std::string(verb.name) + ", ";
    }
    return names + "version";
}

bool blank(std::string_view line)
{
    return line.find_first_not_of(" \t\f\v") == std::string_view::npos;
}

/// The answer to one request line.
Answered respond(std::string_view line, const std::string &userDataDir)
{
    if (!isUtf8(line))
    {
        return {failure(ErrorCode::BadText, "The line is not UTF-8"), ErrorCode::BadText};
    }
    const Json request = Json::parse(line, nullptr, false);
    if (request.is_discarded() || !request.is_object())
    {
        return {failure(ErrorCode::BadRequest,
                        R"(A request is one JSON object on one line: {"do": "split", "text": "...", "id": 1})"),
                ErrorCode::BadRequest};
    }
    std::optional<Json> id;
    if (const auto it = request.find("id"); it != request.end())
    {
        id = *it;
    }
    const auto doing = request.find("do");
    const std::string name = doing != request.end() && doing->is_string() ? doing->get<std::string>() : "";
    if (name == "version")
    {
        return {answer(versionResult(), id), std::nullopt};
    }
    const Verb *verb = findVerb(name);
    if (verb == nullptr)
    {
        return {
            failure(ErrorCode::UnknownVerb, std::format(R"("do" names no verb; the verbs are {})", verbNames()), id),
            ErrorCode::UnknownVerb};
    }
    const auto text = request.find("text");
    if (text == request.end() || !text->is_string())
    {
        return {failure(ErrorCode::BadText, R"(The request has no text: "text": "...")", id), ErrorCode::BadText};
    }
    const auto options = request.find("options");
    try
    {
        prepare(*verb, userDataDir);
    }
    catch (const VerbError &e)
    {
        return {failure(e.code(), e.what(), id), e.code()};
    }
    return answerOf(*verb, text->get<std::string>(), options != request.end() ? *options : Json::object(), id);
}
} // namespace

int32_t serve(std::istream &in, std::ostream &out, std::ostream &err, const std::string &userDataDir, bool timing)
{
    RECORD_CALL();
    // The engine, before the first line is read: the corpus and its tables,
    // then one answer for the rules, the analyser's index and the
    // dictionary's map, so the first request is answered as fast as the rest.
    const Verb &split = *findVerb("split");
    try
    {
        prepare(split, userDataDir);
    }
    catch (const VerbError &e)
    {
        err << "kaiwa_cli serve: " << e.what() << '\n';
        return exitCodeOf(e.code());
    }
    (void)answerOf(split, "日本語を読む", Json::object());

    LineReader reader(in);
    std::string line;
    for (auto status = reader.next(line); status != LineReader::Status::End; status = reader.next(line))
    {
        const auto started = std::chrono::steady_clock::now();
        if (status == LineReader::Status::Line && blank(line))
        {
            continue; // no request, no answer
        }
        Answered answered =
            status == LineReader::Status::TooLong
                ? Answered{failure(ErrorCode::BadRequest, "A request line is at most 1 MiB"), ErrorCode::BadRequest}
                : respond(line, userDataDir);
        if (timing)
        {
            const double ms =
                std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - started).count();
            answered.answer["ms"] = std::round(ms * 1000.0) / 1000.0;
        }
        writeLine(out, toLine(answered.answer));
    }
    return 0;
}
} // namespace KaiwaCli
