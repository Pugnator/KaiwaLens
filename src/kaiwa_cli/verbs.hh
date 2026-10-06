/**
 * @file verbs.hh
 * @brief The engine's verbs of kaiwa_cli (spec 038, contracts/cli.md,
 * docs/ENGINE-CLI.md): what each answers, from which function of the
 * engine, with what loaded.
 *
 * Every answer is said about Japanese by the engine; this file only carries
 * it into the answer's fields (AGENTS.md).
 */

#pragma once

#include "answers.hh"

#include <cstdint>
#include <iosfwd>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace KaiwaCli
{
/// What a verb needs before it answers (research R6).
enum class Needs
{
    Rules,  ///< the rule tables and the patterns; the dictionaries when there are some
    Corpus, ///< the dictionaries
    Tables, ///< the dictionaries and the engine's tables
};

/// A request that could not be answered, with the code its answer carries.
class VerbError : public std::runtime_error
{
  public:
    VerbError(ErrorCode code, const std::string &message);
    ErrorCode code() const noexcept
    {
        return code_;
    }

  private:
    ErrorCode code_;
};

/// An option of a verb: `--name N` in the shell, `"name": N` in serve's
/// options. A whole number of at least 0.
struct VerbOption
{
    std::string_view name;
    std::string_view help;
};

/// One verb of contracts/cli.md.
struct Verb
{
    std::string_view name;
    std::string_view summary; ///< one line, for kaiwa_cli --help
    std::string_view text;    ///< what the text is: a line, a word, a span
    std::string_view example; ///< for kaiwa_cli <verb> --help
    Needs needs;
    std::vector<VerbOption> options;
};

/// The verbs, in contracts/cli.md's order.
const std::vector<Verb> &verbs();

/// The verb named @p name, or null.
const Verb *findVerb(std::string_view name);

/// Opens what @p verb needs, once a process. Throws VerbError: no_corpus
/// when the corpus file is not there, corpus_too_old when its engine tables
/// are not its own, missing_dictionary when it lacks the dictionary the verb
/// reads. A verb that needs only the rules runs without a corpus: a missing
/// one is opened in memory, so nothing is created where it is not.
/// @p userDataDir is kept as the user database's folder.
void prepare(const Verb &verb, const std::string &userDataDir);

/// An answer, and why it is not one when it is not.
struct Answered
{
    Json answer;
    std::optional<ErrorCode> error;
};

/// @p verb's answer to @p text with @p options (an object; empty for
/// none), carrying @p id when the request had one. Never throws: an error is
/// an answer too.
Answered answerOf(const Verb &verb, std::string_view text, const Json &options,
                  const std::optional<Json> &id = std::nullopt);

/// @p answer for a person (contracts/cli.md, "Readable output"); an error's
/// message goes to @p err.
void printReadable(const Verb &verb, const Json &answer, std::ostream &out, std::ostream &err);

/// The exit code an error means (contracts/cli.md): 3 for the corpus, 1 otherwise.
int32_t exitCodeOf(ErrorCode code);

/// Whether @p text is UTF-8: no stray bytes, no overlong or surrogate
/// sequences, nothing above U+10FFFF.
bool isUtf8(std::string_view text);
} // namespace KaiwaCli
