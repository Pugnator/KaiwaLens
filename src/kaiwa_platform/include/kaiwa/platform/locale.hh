/// @file locale.hh
/// @brief Numbers, dates and the learner's languages (spec 026 R11).
///
/// Formats follow the INTERFACE language, not the system's formats
/// setting (spec 024 research R10): a Russian interface shows 1 234,5 and
/// "23 сентября" wherever it runs.
#pragma once

#include <cstdint>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

namespace Kaiwa::Platform::Locale
{

/// The learner's display languages, most preferred first, as
/// language-REGION ("ru-RU", "en-US").
std::vector<std::string> uiLanguages();

/// @p digits ("-1234567.5", as printf "%.*f" writes it) grouped and
/// separated for @p language ("en", "ru", ...).
std::string formatNumber(std::string_view language, std::string_view digits, int32_t decimals);

/// Month and day, as the language writes them.
std::string shortDate(std::string_view language, std::time_t when);

/// Hour and minute, as the language writes them.
std::string shortTime(std::string_view language, std::time_t when);

/// @p when as local time, on any system.
std::tm localTime(std::time_t when);

/// @p when as UTC, on any system.
std::tm utcTime(std::time_t when);

} // namespace Kaiwa::Platform::Locale
