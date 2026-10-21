/// @file telemetry_unsupported.cc
/// @brief Process telemetry where no reader is written yet (Linux, macOS):
/// sample() answers nothing, and the application says so once in its log.

#include "kaiwa/platform/telemetry.hh"

#if defined(KAIWA_TELEMETRY)

namespace Kaiwa::Platform::Telemetry
{

std::optional<Sample> sample()
{
    return std::nullopt;
}

void close()
{
}

} // namespace Kaiwa::Platform::Telemetry

#endif // KAIWA_TELEMETRY
