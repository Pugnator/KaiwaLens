/// @file telemetry.hh
/// @brief Debug builds: this process's CPU, memory, handles and threads,
/// sampled once a second into telemetry.csv beside log.txt and summed up in
/// the log every 30 s (kaiwa/platform/telemetry.hh reads the counters).
/// Declared only where KAIWA_TELEMETRY is defined: Debug builds, or cmake
/// -DKAIWA_TELEMETRY=ON for a Release build being measured.
#pragma once

#if defined(KAIWA_TELEMETRY)

namespace KaiwaUI::Telemetry
{

/// Starts the sampling thread; the file starts empty each run.
void start();

/// Joins it, after a last line in the log with the run's peaks.
void stop();

} // namespace KaiwaUI::Telemetry

#endif // KAIWA_TELEMETRY
