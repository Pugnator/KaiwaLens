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

    bool isOpen() const;

    /// Stop every stream and the connection.
    void close();

    /// The connection and the streams; the PipeWire callbacks reach it.
    class Impl;

  private:
    std::unique_ptr<Impl> impl_;
};

} // namespace Kaiwa::Platform::PipeWire
