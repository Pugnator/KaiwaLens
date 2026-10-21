/// @file pipewire_stream.hh
/// @brief Frames from the ScreenCast portal's PipeWire streams (spec 026
/// T073, research R5).
///
/// libpipewire is opened at run time (dlopen), so the package does not
/// depend on it and an X11 desktop without PipeWire is not affected. One
/// remote connection on the portal's descriptor carries one stream per
/// monitor the learner shared; each stream keeps its latest frame as BGRA.
#pragma once

#include "kaiwa/platform/capture.hh"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Kaiwa::Platform::PipeWire
{

/// libpipewire can be loaded; else why not.
bool available(std::string &reason);

/// What a stream said about one frame (spec 067): the pixels as the stream
/// gives them, and, where the compositor sent them, what changed and where
/// the pointer is. All in the stream's own pixels.
struct StreamFrame
{
    Image image;
    std::uint64_t sequence = 0;
    bool damageKnown = false;   ///< false: assume the whole frame changed
    std::vector<Rect> damage;   ///< merged over the frames skipped since the last call
    bool cursorKnown = false;   ///< the pointer is on this stream
    int32_t cursorX = 0;
    int32_t cursorY = 0;
};

class Streams
{
  public:
    Streams();
    ~Streams();
    Streams(const Streams &) = delete;
    Streams &operator=(const Streams &) = delete;

    /// Connect to the remote on @p fd (taken over) and open one input
    /// stream per node. False with @p error when nothing could be opened.
    bool open(int32_t fd, const std::vector<std::uint32_t> &nodes, std::string &error);

    /// The latest frame of @p node, waiting up to @p waitMs for a first
    /// one; false when none came (the reason in @p error).
    bool latestFrame(std::uint32_t node, Image &out, int32_t waitMs, std::string &error);

    /// The newest frame of @p node whose sequence is above @p after,
    /// waiting up to @p waitMs for one. False with an empty @p error when
    /// none came in time (a still screen); with an @p error when the stream
    /// failed.
    bool nextFrame(std::uint32_t node, std::uint64_t after, int32_t waitMs, StreamFrame &out, std::string &error);

    bool isOpen() const;

    /// Stop every stream and the connection.
    void close();

    /// The connection and the streams; the PipeWire callbacks reach it.
    class Impl;

  private:
    std::unique_ptr<Impl> impl_;
};

} // namespace Kaiwa::Platform::PipeWire
