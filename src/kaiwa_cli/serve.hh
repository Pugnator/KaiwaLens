/**
 * @file serve.hh
 * @brief kaiwa_cli serve: one engine kept by another program (spec 038,
 * contracts/protocol.md, docs/ENGINE-CLI.md).
 */

#pragma once

#include <cstdint>
#include <iosfwd>
#include <string>

namespace KaiwaCli
{
/// Answers the requests of @p in on @p out, one JSON object a line each
/// way, in their order, until @p in ends; then 0. The engine is loaded
/// before the first line is read, and a corpus that cannot be used ends it
/// there: its message on @p err, and the exit code of its error. @p timing
/// adds `ms`, how long each answer took, to every answer. @p userDataDir is
/// kept as the user database's folder (prepare()).
int32_t serve(std::istream &in, std::ostream &out, std::ostream &err, const std::string &userDataDir, bool timing);
} // namespace KaiwaCli
