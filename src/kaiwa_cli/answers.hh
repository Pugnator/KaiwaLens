/**
 * @file answers.hh
 * @brief The shape of every answer kaiwa_cli writes in --json and serve
 * (spec 038, contracts/answers.md, docs/ENGINE-CLI.md): one JSON object a
 * line, schema version 1.
 */

#pragma once

#include <cstdint>
#include <nlohmann/json.hpp>

#include <optional>
#include <string>
#include <string_view>

namespace KaiwaCli
{
/// The answers keep their fields in the order the document lists them.
using Json = nlohmann::ordered_json;

/// The schema version every answer carries as `v`.
inline constexpr int32_t kSchemaVersion = 1;

/// Why a request was not answered (contracts/answers.md).
enum class ErrorCode
{
    UnknownVerb,
    BadRequest,
    BadText,
    BadOption,
    NoCorpus,
    CorpusTooOld,
    MissingDictionary,
    Internal,
};

/// The code as the answer writes it (`unknown_verb`, ...).
std::string_view codeName(ErrorCode code);

/// The terms a dictionary's or a sentence collection's text travels under.
struct Licence
{
    std::string_view name;
    std::string_view url;
    std::string_view attribution;
};

/// JMdict: lookup's entries.
extern const Licence kJmdictLicence;
/// Tatoeba: examples' sentences.
extern const Licence kTatoebaLicence;

/// An answer that holds @p result, with the request's @p id when it had one
/// and the @p licence its text travels under, when it carries such text.
Json answer(Json result, const std::optional<Json> &id = std::nullopt, const Licence *licence = nullptr);

/// An answer that says why there is none: @p message is for a reader and
/// names what to do.
Json failure(ErrorCode code, std::string message, const std::optional<Json> &id = std::nullopt);

/// @p answer as one line: no indentation, non-ASCII as it is (not \u
/// escapes), invalid UTF-8 replaced rather than thrown on, and a newline.
std::string toLine(const Json &answer);
} // namespace KaiwaCli
