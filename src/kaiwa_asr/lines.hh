/**
 * @file lines.hh
 * @brief The JSON lines kaiwa_asr writes on standard output
 * (contracts/kaiwa-asr.md): the v1 envelope of docs/ENGINE-CLI.md, one
 * flushed line each, fields absent rather than null.
 */

#pragma once

#include <string>

namespace KaiwaAsr
{
struct Line;

/// Binary standard streams on Windows, so UTF-8 and PCM pass byte for byte.
void binaryStandardStreams();

void writeReady(const std::string &model, const std::string &kind, long loadMs, long verifyMs, bool loaded);
void writeLine(const Line &line);
void writeFile(const std::string &path, double durationSeconds, long recogniseMs, const std::string &text);
void writeDropped(double seconds);
void writeError(const std::string &code, const std::string &message);
} // namespace KaiwaAsr
