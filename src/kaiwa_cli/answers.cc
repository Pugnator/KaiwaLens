/**
 * @file answers.cc
 * @brief The answer envelope of kaiwa_cli (spec 038, contracts/answers.md).
 */

#include "answers.hh"

#include <utility>

namespace KaiwaCli
{
std::string_view codeName(ErrorCode code)
{
    switch (code)
    {
    case ErrorCode::UnknownVerb:
        return "unknown_verb";
    case ErrorCode::BadRequest:
        return "bad_request";
    case ErrorCode::BadText:
        return "bad_text";
    case ErrorCode::BadOption:
        return "bad_option";
    case ErrorCode::NoCorpus:
        return "no_corpus";
    case ErrorCode::CorpusTooOld:
        return "corpus_too_old";
    case ErrorCode::MissingDictionary:
        return "missing_dictionary";
    case ErrorCode::Internal:
        break;
    }
    return "internal";
}

const Licence kJmdictLicence{"JMdict", "https://www.edrdg.org/jmdict/j_jmdict.html",
                             "CC BY-SA 4.0, the Electronic Dictionary Research and Development Group"};
const Licence kTatoebaLicence{"Tatoeba", "https://tatoeba.org", "CC BY 2.0 FR"};

namespace
{
Json envelope(const std::optional<Json> &id, bool ok)
{
    Json out = Json::object();
    out["v"] = kSchemaVersion;
    if (id.has_value())
    {
        out["id"] = *id;
    }
    out["ok"] = ok;
    return out;
}
} // namespace

Json answer(Json result, const std::optional<Json> &id, const Licence *licence)
{
    Json out = envelope(id, true);
    out["result"] = std::move(result);
    if (licence != nullptr)
    {
        out["licence"] = Json{{"name", licence->name}, {"url", licence->url}, {"attribution", licence->attribution}};
    }
    return out;
}

Json failure(ErrorCode code, std::string message, const std::optional<Json> &id)
{
    Json out = envelope(id, false);
    out["error"] = Json{{"code", codeName(code)}, {"message", std::move(message)}};
    return out;
}

std::string toLine(const Json &answer)
{
    std::string line = answer.dump(-1, ' ', false, Json::error_handler_t::replace);
    line.push_back('\n');
    return line;
}
} // namespace KaiwaCli
