#include "lines.hh"

#include <cmath>
#include <cstdio>
#include <iostream>
#include <mutex>

#include <nlohmann/json.hpp>

#include "recognizer.hh"

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

namespace KaiwaAsr
{
namespace
{
double rounded(double seconds)
{
    return std::round(seconds * 100.0) / 100.0;
}

void put(const nlohmann::json &envelope)
{
    // Lines come from more than one thread (an unfinished line is decoded off
    // the audio thread): one at a time, so two never interleave.
    static std::mutex writing;
    const std::lock_guard<std::mutex> lock(writing);
    // A model could emit a byte sequence that is not UTF-8; replace it
    // rather than throw in the middle of a stream.
    std::cout << envelope.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace) << '\n' << std::flush;
}

nlohmann::json ok(nlohmann::json result)
{
    return {{"v", 1}, {"ok", true}, {"result", std::move(result)}};
}
} // namespace

void binaryStandardStreams()
{
#ifdef _WIN32
    _setmode(_fileno(stdin), _O_BINARY);
    _setmode(_fileno(stdout), _O_BINARY);
#endif
}

void writeReady(const std::string &model, const std::string &kind, long loadMs, long verifyMs, bool loaded)
{
    nlohmann::json result = {{"event", "ready"}, {"model", model}, {"kind", kind}, {"verify_ms", verifyMs}};
    if (loaded)
    {
        result["load_ms"] = loadMs;
    }
    put(ok(std::move(result)));
}

void writeLine(const Line &line)
{
    nlohmann::json result = {{"event", "line"},   {"t0", rounded(line.t0)}, {"t1", rounded(line.t1)},
                             {"text", line.text}, {"final", line.final},    {"at", rounded(line.at)}};
    if (line.queuedAt != std::chrono::steady_clock::time_point{} &&
        line.decodeStartedAt != std::chrono::steady_clock::time_point{})
    {
        result["queue_ms"] = std::chrono::duration<double, std::milli>(line.decodeStartedAt - line.queuedAt).count();
        result["decode_ms"] = std::chrono::duration<double, std::milli>(line.emittedAt - line.decodeStartedAt).count();
    }
    put(ok(std::move(result)));
}

void writeFile(const std::string &path, double durationSeconds, long recogniseMs, const std::string &text)
{
    put(ok({{"event", "file"},
            {"path", path},
            {"duration_s", rounded(durationSeconds)},
            {"recognise_ms", recogniseMs},
            {"text", text}}));
}

void writeDropped(double seconds)
{
    put(ok({{"event", "dropped"}, {"seconds", rounded(seconds)}}));
}

void writeError(const std::string &code, const std::string &message)
{
    put({{"v", 1}, {"ok", false}, {"error", {{"code", code}, {"message", message}}}});
}
} // namespace KaiwaAsr
