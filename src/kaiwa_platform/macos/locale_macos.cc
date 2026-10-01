/// @file locale_macos.cc
/// @brief The learner's languages on macOS (spec 028 T042, research R11;
/// spec 032 T034).
///
/// macOS keeps the learner's languages in System Settings, and a program
/// started from the Finder gets no LANG to read them from. CoreFoundation's
/// CFLocaleCopyPreferredLanguages answers, most preferred first ("ru-RU",
/// "en-US", "zh-Hans-CN"). Plain C++: CoreFoundation is a C interface.
/// Number and date formats stay with posix/locale_posix.cc.

#include "../posix/posix_internal.hh"

#include <CoreFoundation/CoreFoundation.h>

#include <string>
#include <vector>

namespace Kaiwa::Platform::Posix
{

std::vector<std::string> systemPreferredLanguages()
{
    std::vector<std::string> out;
    CFArrayRef languages = CFLocaleCopyPreferredLanguages();
    if (languages == nullptr)
    {
        return out;
    }
    const CFIndex count = CFArrayGetCount(languages);
    for (CFIndex i = 0; i < count; ++i)
    {
        const auto language = static_cast<CFStringRef>(CFArrayGetValueAtIndex(languages, i));
        char buffer[64] = {};
        if (language != nullptr && CFStringGetCString(language, buffer, sizeof buffer, kCFStringEncodingUTF8))
        {
            out.emplace_back(buffer);
        }
    }
    CFRelease(languages);
    return out;
}

} // namespace Kaiwa::Platform::Posix
