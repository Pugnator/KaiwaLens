/// @file locale_posix.cc
/// @brief Numbers, dates and the display languages off Windows (spec 026
/// T022; the stand-in written for T002, moved here from ui_text.cc).
///
/// Formats follow the INTERFACE language (spec 024 research R10), and give
/// what Windows gives the shipped languages - en-US "1,234.5", "September
/// 23", "3:04 PM"; ru-RU "1 234,5" with a no-break space, "23 сентября"
/// with the month in the genitive, "15:04" - so a Russian interface reads
/// the same on both systems, whatever locales the system has generated.
/// Other languages get the separators Windows gives them and the ISO date
/// the Windows code falls back to. T041 decides whether the learner's
/// system locale should fill in for languages not listed here.

#include "kaiwa/platform/locale.hh"
#include "posix_internal.hh"

#include <cstdint>
#include <algorithm>
#include <cstdio>

namespace Kaiwa::Platform::Locale
{

namespace
{
std::string_view base(std::string_view language)
{
    return language.substr(0, language.find_first_of("-_"));
}
} // namespace

std::vector<std::string> uiLanguages()
{
    // The system's own list first, where it keeps one (macOS: a program the
    // Finder starts has no LANG); then the POSIX message-language variables,
    // most preferred first, as "ru-RU".
    if (auto preferred = Posix::systemPreferredLanguages(); !preferred.empty())
    {
        return preferred;
    }
    std::vector<std::string> languages;
    const auto add = [&languages](std::string value)
    {
        value = value.substr(0, value.find_first_of(".@"));
        if (value.empty() || value == "C" || value == "POSIX")
        {
            return;
        }
        std::replace(value.begin(), value.end(), '_', '-');
        languages.push_back(value);
    };
    if (const char *list = Posix::environment("LANGUAGE"); list != nullptr && *list != '\0')
    {
        std::string all(list);
        for (std::size_t start = 0; start <= all.size();)
        {
            const std::size_t end = std::min(all.find(':', start), all.size());
            add(all.substr(start, end - start));
            start = end + 1;
        }
    }
    for (const char *name : {"LC_ALL", "LC_MESSAGES", "LANG"})
    {
        if (const char *value = Posix::environment(name); value != nullptr && *value != '\0')
        {
            add(value);
            break;
        }
    }
    return languages;
}

std::string formatNumber(std::string_view language, std::string_view digits, int32_t decimals)
{
    const std::string_view code = base(language);
    const bool comma = code == "ru" || code == "uk" || code == "pl" || code == "de";
    const std::string decimal = comma ? "," : ".";
    const std::string thousand = code == "de" ? "." : comma ? "\xC2\xA0" : ",";

    std::string text(digits);
    std::string sign;
    if (!text.empty() && text[0] == '-')
    {
        sign = "-";
        text.erase(0, 1);
    }
    const std::size_t dot = text.find('.');
    std::string whole = text.substr(0, dot);
    std::string fraction = dot == std::string::npos ? "" : text.substr(dot + 1);
    fraction.resize(static_cast<std::size_t>(std::max(decimals, 0)), '0');

    std::string grouped;
    for (std::size_t i = 0; i < whole.size(); ++i)
    {
        if (i > 0 && (whole.size() - i) % 3 == 0)
        {
            grouped += thousand;
        }
        grouped += whole[i];
    }
    return sign + grouped + (fraction.empty() ? "" : decimal + fraction);
}

std::string shortDate(std::string_view language, std::time_t when)
{
    const std::tm local = localTime(when);
    static const char *const kRussian[12] = {
        "\xD1\x8F\xD0\xBD\xD0\xB2\xD0\xB0\xD1\x80\xD1\x8F" /* января */,
        "\xD1\x84\xD0\xB5\xD0\xB2\xD1\x80\xD0\xB0\xD0\xBB\xD1\x8F" /* февраля */,
        "\xD0\xBC\xD0\xB0\xD1\x80\xD1\x82\xD0\xB0" /* марта */,
        "\xD0\xB0\xD0\xBF\xD1\x80\xD0\xB5\xD0\xBB\xD1\x8F" /* апреля */,
        "\xD0\xBC\xD0\xB0\xD1\x8F" /* мая */,
        "\xD0\xB8\xD1\x8E\xD0\xBD\xD1\x8F" /* июня */,
        "\xD0\xB8\xD1\x8E\xD0\xBB\xD1\x8F" /* июля */,
        "\xD0\xB0\xD0\xB2\xD0\xB3\xD1\x83\xD1\x81\xD1\x82\xD0\xB0" /* августа */,
        "\xD1\x81\xD0\xB5\xD0\xBD\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* сентября */,
        "\xD0\xBE\xD0\xBA\xD1\x82\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* октября */,
        "\xD0\xBD\xD0\xBE\xD1\x8F\xD0\xB1\xD1\x80\xD1\x8F" /* ноября */,
        "\xD0\xB4\xD0\xB5\xD0\xBA\xD0\xB0\xD0\xB1\xD1\x80\xD1\x8F" /* декабря */};
    static const char *const kEnglish[12] = {"January", "February", "March",     "April",   "May",      "June",
                                             "July",    "August",   "September", "October", "November", "December"};
    const std::string_view code = base(language);
    const int32_t month = std::clamp(local.tm_mon, 0, 11);
    if (code == "ru")
    {
        return std::to_string(local.tm_mday) + " " + kRussian[month];
    }
    if (code == "en" || code == "pseudo")
    {
        return std::string(kEnglish[month]) + " " + std::to_string(local.tm_mday);
    }
    return std::to_string(local.tm_year + 1900) + "-" + std::to_string(local.tm_mon + 1) + "-" +
           std::to_string(local.tm_mday);
}

std::string shortTime(std::string_view language, std::time_t when)
{
    const std::tm local = localTime(when);
    char text[16];
    const std::string_view code = base(language);
    if (code == "en" || code == "pseudo")
    {
        const int32_t hour = local.tm_hour % 12 == 0 ? 12 : local.tm_hour % 12;
        (void)std::snprintf(text, sizeof text, "%d:%02d %s", hour, local.tm_min, local.tm_hour < 12 ? "AM" : "PM");
        return text;
    }
    (void)std::snprintf(text, sizeof text, "%02d:%02d", local.tm_hour, local.tm_min);
    return text;
}

std::tm localTime(std::time_t when)
{
    std::tm local{};
    localtime_r(&when, &local);
    return local;
}

std::tm utcTime(std::time_t when)
{
    std::tm utc{};
    gmtime_r(&when, &utc);
    return utc;
}

} // namespace Kaiwa::Platform::Locale

#if !defined(__APPLE__)
namespace Kaiwa::Platform::Posix
{
std::vector<std::string> systemPreferredLanguages()
{
    return {}; // Linux keeps the learner's languages in the environment
}
} // namespace Kaiwa::Platform::Posix
#endif
