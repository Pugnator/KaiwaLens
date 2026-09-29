/// @file prompt_macos.mm
/// @brief The system's own message boxes on macOS (spec 028 T011, research
/// R15).
///
/// CFUserNotificationDisplayAlert: safe from any thread, as Fatal needs from
/// a dying worker, and it blocks only its caller. macOS gives its own "OK"
/// in the system's language. A question needs its two answers from the
/// interface's phrases, which arrive with T020; until then askYesNo shows
/// nothing and answers no, the choice that changes nothing, and says so in
/// the log.

#include "kaiwa/platform/prompt.hh"
#include "macos_internal.hh"

#import <CoreFoundation/CoreFoundation.h>

#include "logger/log.hpp"

namespace Kaiwa::Platform
{

namespace
{
CFOptionFlags levelFor(Prompt::Kind kind)
{
    switch (kind)
    {
    case Prompt::Kind::Information:
    case Prompt::Kind::Question:
        return kCFUserNotificationNoteAlertLevel;
    case Prompt::Kind::Warning:
        return kCFUserNotificationCautionAlertLevel;
    case Prompt::Kind::Error:
        return kCFUserNotificationStopAlertLevel;
    }
    return kCFUserNotificationPlainAlertLevel;
}

CFStringRef cfString(const std::string &text)
{
    return CFStringCreateWithBytes(kCFAllocatorDefault, reinterpret_cast<const UInt8 *>(text.data()),
                                   static_cast<CFIndex>(text.size()), kCFStringEncodingUTF8, false);
}
} // namespace

namespace Prompt
{
void tell(const std::string &title, const std::string &text, Kind kind, GLFWwindow *)
{
    CFStringRef cfTitle = cfString(title);
    CFStringRef cfText = cfString(text);
    CFOptionFlags answer = 0;
    CFUserNotificationDisplayAlert(0, levelFor(kind), nullptr, nullptr, nullptr, cfTitle, cfText, nullptr, nullptr,
                                   nullptr, &answer);
    if (cfTitle != nullptr)
    {
        CFRelease(cfTitle);
    }
    if (cfText != nullptr)
    {
        CFRelease(cfText);
    }
}

bool askYesNo(const std::string &title, const std::string &text, Kind, GLFWwindow *)
{
    LOG_INFO("Prompt: a question is not asked on macOS before spec 028 T020; answered no: {}: {}\n", title, text);
    return false;
}
} // namespace Prompt

ServiceChoice MacOS::promptChoice()
{
    return {"Prompt", "cfusernotification", ServiceState::Ready,
            "questions are answered no until spec 028 T020 gives them their buttons"};
}

} // namespace Kaiwa::Platform
