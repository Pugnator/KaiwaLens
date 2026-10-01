/// @file refusals.hh
/// @brief What the learner is told when the desktop refuses or lacks a
///        service, in their language, once per run (spec 032 US3,
///        contracts/refusal-codes.md).
///
/// The platform reports a refusal as a code (Kaiwa::Platform::Refusal) and
/// an English detail for the log. This is where a code becomes phrases: the
/// title, the body and the one sentence that says what to do. Drawing stays
/// with the surface that already shows each refusal - the capture status,
/// a tray balloon, the menu window, the card's voice popup, the start-up
/// prompt - so this module only answers "which phrases" and "shown yet?".
#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace KaiwaUI::Refusals
{

/// Where a refusal is shown. Each surface already exists; the refusal
/// only chooses its phrases.
enum class Surface
{
    CaptureStatus, ///< the overlay's status line
    TrayBalloon,   ///< a notification from the tray icon
    MenuWindow,    ///< the tray menu opened as a window
    VoicePopup,    ///< the card's "set up a Japanese voice" popup
    StartupPrompt, ///< a system message box before any window exists
};

struct Entry
{
    std::string_view code;  ///< Kaiwa::Platform::Refusal::*
    std::string_view title; ///< a lang key, or empty where the surface has no title
    std::string_view body;  ///< a lang key
    std::string_view doKey; ///< the lang key of the what-to-do sentence (may be the body itself)
    Surface surface = Surface::CaptureStatus;
};

/// Every code the platform can report, with its phrases.
const std::vector<Entry> &catalogue();

/// The entry for @p code, or nullptr for a code this build does not know.
const Entry *find(std::string_view code);

enum class Show
{
    First,        ///< show it now; it is marked as shown
    AlreadyShown, ///< shown earlier this run: log it, show nothing
    Unknown,      ///< not a known code: the caller shows its generic text
};

/// Whether the refusal @p code should be shown now. A known code is shown
/// once per run (FR-009); every later call answers AlreadyShown.
Show show(std::string_view code);

/// A refusal in the learner's language, ready for its surface.
struct Message
{
    std::string title;
    std::string body; ///< what is wrong, then on its own line what to do
};

/// What to say about a service's refusal reported as @p reason ("<code>:
/// <detail>"), in the current interface language, or nothing: a code
/// without a message surface of its own here (the capture status, the
/// menu window and the card's voice popup draw theirs), or an unasked
/// refusal already said this run. @p command fills {command}. A Hotkeys
/// refusal without a code is the portal's older wording, read as
/// shortcut-refused.
std::optional<Message> messageFor(std::string_view service, std::string_view reason, std::string_view command);

/// The startup refusal @p code (no-xwayland), said every time: the
/// application stops after it.
std::optional<Message> startupMessage(std::string_view code);

/// Forget what was shown (tests only).
void resetForTests();

} // namespace KaiwaUI::Refusals
