/// @file locale_win32.cc
/// @brief Numbers, dates and the display languages on Windows: NLS, moved
/// from kaiwa_app's ui_text.cc (spec 026 T022).
///
/// Formats follow the INTERFACE language, not the formats setting (spec
/// 024 research R10): the language's own Windows locale gives the
/// separators, the month-and-day picture and the clock.

#include "kaiwa/platform/locale.hh"
#include "win32_internal.hh"

#include <cstdint>
#include <cstdio>
#include <map>

#ifndef LOCALE_SMONTHDAY
#define LOCALE_SMONTHDAY 0x00000078 // the locale's month-and-day picture ("MMMM d", "d MMMM")
#endif

namespace Kaiwa::Platform::Locale
{

namespace
{
/// The Windows locale whose number and date conventions the interface
/// language follows. The pseudo-language borrows English's.
std::wstring localeFor(std::string_view code)
{
    static const std::map<std::string, std::wstring, std::less<>> kRegions = {
        {"en", L"en-US"}, {"ru", L"ru-RU"}, {"uk", L"uk-UA"}, {"pl", L"pl-PL"}, {"de", L"de-DE"},
    };
    if (code == "pseudo")
    {
        return L"en-US";
    }
    const auto found = kRegions.find(code);
    return found != kRegions.end() ? found->second : Win32::widen(code);
}

std::wstring localeInfo(const std::wstring &locale, LCTYPE type, const wchar_t *fallback)
{
    wchar_t buffer[32] = {};
    return GetLocaleInfoEx(locale.c_str(), type, buffer, 32) > 0 ? std::wstring(buffer) : std::wstring(fallback);
}

/// "3;0" -> 3, "3;2;0" -> 32: NUMBERFMTW's encoding of LOCALE_SGROUPING.
UINT groupingOf(const std::wstring &text)
{
    UINT value = 0;
    for (std::size_t i = 0; i < text.size(); ++i)
    {
        const wchar_t c = text[i];
        if (c >= L'0' && c <= L'9')
        {
            const bool lastZero = c == L'0' && i + 1 == text.size() && i > 0;
            if (!lastZero)
            {
                value = value * 10 + static_cast<UINT>(c - L'0');
            }
        }
    }
    return value == 0 ? 3 : value;
}

SYSTEMTIME systemTime(const std::tm &local)
{
    SYSTEMTIME st{};
    st.wYear = static_cast<WORD>(local.tm_year + 1900);
    st.wMonth = static_cast<WORD>(local.tm_mon + 1);
    st.wDay = static_cast<WORD>(local.tm_mday);
    st.wDayOfWeek = static_cast<WORD>(local.tm_wday);
    st.wHour = static_cast<WORD>(local.tm_hour);
    st.wMinute = static_cast<WORD>(local.tm_min);
    return st;
}
} // namespace

std::vector<std::string> uiLanguages()
{
    // The display languages, most preferred first: "ru-RU", "en-US" - the
    // display language, not the formats one (spec 024 research R10).
    std::vector<std::string> languages;
    ULONG count = 0;
    ULONG size = 0;
    if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, nullptr, &size) && size > 0)
    {
        std::wstring buffer(size, L'\0');
        if (GetUserPreferredUILanguages(MUI_LANGUAGE_NAME, &count, buffer.data(), &size))
        {
            // A double-NUL-terminated list: "ru-RU\0en-US\0\0".
            for (const wchar_t *p = buffer.c_str(); *p != L'\0'; p += wcslen(p) + 1)
            {
                languages.push_back(Win32::narrow(p));
            }
        }
    }
    return languages;
}

std::string formatNumber(std::string_view language, std::string_view digits, int32_t decimals)
{
    const std::wstring locale = localeFor(language);
    const std::wstring wideDigits = Win32::widen(digits);
    const std::wstring decimal = localeInfo(locale, LOCALE_SDECIMAL, L".");
    const std::wstring thousand = localeInfo(locale, LOCALE_STHOUSAND, L",");
    const std::wstring grouping = localeInfo(locale, LOCALE_SGROUPING, L"3;0");
    const std::wstring negative = localeInfo(locale, LOCALE_INEGNUMBER, L"1");

    NUMBERFMTW fmt{};
    fmt.NumDigits = static_cast<UINT>(decimals);
    fmt.LeadingZero = 1;
    fmt.Grouping = groupingOf(grouping);
    fmt.lpDecimalSep = const_cast<wchar_t *>(decimal.c_str());
    fmt.lpThousandSep = const_cast<wchar_t *>(thousand.c_str());
    fmt.NegativeOrder = static_cast<UINT>(negative.empty() ? 1 : negative[0] - L'0');

    wchar_t buffer[96] = {};
    if (GetNumberFormatEx(locale.c_str(), 0, wideDigits.c_str(), &fmt, buffer, 96) <= 0)
    {
        return std::string(digits);
    }
    return Win32::narrow(buffer);
}

std::string shortDate(std::string_view language, std::time_t when)
{
    const std::tm local = localTime(when);
    const SYSTEMTIME st = systemTime(local);

    // The month-and-day picture, passed explicitly: the DATE_MONTHDAY flag
    // that should select it fails on Windows 10 19045 (measured 2026-09-23)
    // and the call fell back to "23.09.2026".
    const std::wstring locale = localeFor(language);
    const std::wstring picture = localeInfo(locale, LOCALE_SMONTHDAY, L"");
    wchar_t buffer[80] = {};
    if ((picture.empty() || GetDateFormatEx(locale.c_str(), 0, &st, picture.c_str(), buffer, 80, nullptr) <= 0) &&
        GetDateFormatEx(locale.c_str(), DATE_SHORTDATE, &st, nullptr, buffer, 80, nullptr) <= 0)
    {
        return std::to_string(st.wYear) + "-" + std::to_string(st.wMonth) + "-" + std::to_string(st.wDay);
    }
    return Win32::narrow(buffer);
}

std::string shortTime(std::string_view language, std::time_t when)
{
    const std::tm local = localTime(when);
    const SYSTEMTIME st = systemTime(local);
    const std::wstring locale = localeFor(language);
    wchar_t buffer[40] = {};
    if (GetTimeFormatEx(locale.c_str(), TIME_NOSECONDS, &st, nullptr, buffer, 40) <= 0)
    {
        char fallback[8];
        std::snprintf(fallback, sizeof fallback, "%02d:%02d", local.tm_hour, local.tm_min);
        return fallback;
    }
    return Win32::narrow(buffer);
}

std::tm localTime(std::time_t when)
{
    std::tm local{};
    localtime_s(&local, &when);
    return local;
}

std::tm utcTime(std::time_t when)
{
    std::tm utc{};
    gmtime_s(&utc, &when);
    return utc;
}

} // namespace Kaiwa::Platform::Locale
