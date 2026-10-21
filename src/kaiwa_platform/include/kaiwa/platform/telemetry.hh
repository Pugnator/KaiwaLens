/// @file telemetry.hh
/// @brief This process's resource counters, for debugging: CPU, memory,
/// handles, threads, GPU. Declared only where KAIWA_TELEMETRY is defined
/// (Debug builds, or cmake -DKAIWA_TELEMETRY=ON); a learner's build has none
/// of it.
#pragma once

#if defined(KAIWA_TELEMETRY)

#include <cstdint>
#include <optional>

namespace Kaiwa::Platform::Telemetry
{

/// One reading. A value the system did not give is negative.
struct Sample
{
    double cpu = -1.0;           ///< this process, percent of all cores
    double systemCpu = -1.0;     ///< every process, percent of all cores
    int64_t workingSet = -1;     ///< bytes
    int64_t peakWorkingSet = -1; ///< bytes
    int64_t privateBytes = -1;   ///< bytes committed
    int64_t handles = -1;        ///< kernel handles
    int64_t threads = -1;        ///< threads
    int64_t gdiObjects = -1;     ///< GDI objects (Windows)
    int64_t userObjects = -1;    ///< USER objects (Windows)
    double ioBytesPerSec = -1.0; ///< reads, writes and other I/O
    double pageFaultsPerSec = -1.0;
    double gpu = -1.0;            ///< the busiest GPU engine type, percent
    int64_t gpuDedicated = -1;    ///< bytes of the GPU's own memory
    int64_t gpuShared = -1;       ///< bytes of system memory the GPU uses
    int64_t systemAvailable = -1; ///< bytes of physical memory free
};

/// Reads the counters now. CPU and the rates need two readings: the first
/// call opens the queries and answers them as -1. Nothing where the system
/// has no reader (every system but Windows so far). One thread at a time.
std::optional<Sample> sample();

/// Closes the queries; the next sample() opens them again.
void close();

} // namespace Kaiwa::Platform::Telemetry

#endif // KAIWA_TELEMETRY
