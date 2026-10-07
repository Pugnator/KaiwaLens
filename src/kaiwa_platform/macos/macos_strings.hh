/// @file macos_strings.hh
/// @brief Text across the Objective-C line, where nil and NULL are answers.
/// Objective-C++: for the .mm files only (macos_internal.hh stays plain C++).
///
/// stringWithUTF8String: answers nil for bytes that are not UTF-8, and an
/// AppKit title or an AVFoundation identifier of nil throws; UTF8String can
/// answer NULL, and a std::string or a log line built from NULL crashes.
/// clang-tidy's analyzer named six such crossings on the first Apple Silicon
/// run (NullablePassedToNonnull, 2026-10-07); they all go through here.
#pragma once

#import <Foundation/Foundation.h>

#include <string>

namespace Kaiwa::Platform::MacOS
{

/// @p text as an NSString: empty, never nil, when it is not valid UTF-8.
inline NSString *_Nonnull toNSString(const std::string &text)
{
    NSString *converted = [NSString stringWithUTF8String:text.c_str()];
    return converted != nil ? converted : @"";
}

/// @p text as UTF-8: empty for nil, and for a string UTF8String cannot give.
inline std::string fromNSString(NSString *_Nullable text)
{
    const char *utf8 = text != nil ? text.UTF8String : nullptr;
    return utf8 != nullptr ? std::string(utf8) : std::string();
}

} // namespace Kaiwa::Platform::MacOS
