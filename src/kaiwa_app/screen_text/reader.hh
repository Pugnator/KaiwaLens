/// @file reader.hh
/// @brief What the screen text session asks of the recogniser (spec 067
/// T015, T016): whether it can read, a crop read on its background lane, and
/// the answer back.
///
/// The session reaches the recogniser only through these, so that the
/// interface tests' host, which has no recogniser, runs the real session
/// against a stand-in (spec 067 T064). In the application they are
/// OCRManager's background lane (reader.cc).
#pragma once

#include "kaiwa/platform/capture.hh"

#include <cstdint>
#include <functional>

namespace Kaiwa::OCR
{
struct OCREngineResult;
}

namespace Kaiwa::ScreenText::Reader
{

/// Whether the recogniser is loaded and can take a read.
bool ready();

/// Where each finished read goes: its job id and what was recognised.
/// nullptr: no one listens, and a read that finishes is dropped.
void setResultCallback(std::function<void(uint64_t, Kaiwa::OCR::OCREngineResult &&)> callback);

/// Reads @p crop (desktop origin and scale in the image) on the background
/// lane as job @p jobId; it waits while a capture or Watch reads.
void submit(uint64_t jobId, const Platform::Image &crop);

/// How long a read may take before it is given up, in milliseconds.
int32_t timeoutMs();

} // namespace Kaiwa::ScreenText::Reader
