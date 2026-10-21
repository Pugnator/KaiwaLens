/// @file portal_screencast.hh
/// @brief Reading the screen on a Wayland session through the ScreenCast
/// portal and PipeWire (spec 026 T073, research R5).
///
/// The portal asks the learner once which screens to share; the answer is
/// a PipeWire stream per screen and a restore token that reopens the same
/// screens next time without the dialog (persist_mode 2). A grab takes the
/// latest frame of the screen holding the selection and cuts it out; the
/// streams stay open while grabs keep coming and are released after a
/// quiet spell, from Platform::pump().
#pragma once

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/screen_stream.hh"
#include "kaiwa/platform/session.hh"
#include "dbus.hh"
#include "portal.hh"

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace Kaiwa::Platform::PortalCapture
{

/// What Start gave: the session, its streams and the token for next time.
struct Session
{
    std::string handle;
    std::vector<Portal::Stream> streams;
    std::string restoreToken;
    int32_t pipewireFd = -1; ///< the caller's, to hand to PipeWire::Streams::open
};

/// CreateSession, SelectSources, Start and OpenPipeWireRemote on @p bus.
/// @p portalVersion decides whether persist_mode and @p restoreToken are
/// asked for (version 4 and later). Start waits @p startTimeoutMs for the
/// learner's answer to the dialog. False with @p state Refused (the learner
/// or the desktop said no) or Unavailable (no answer, no descriptor) and
/// @p error in words.
bool startSession(DBus::Connection &bus, int32_t portalVersion, const std::string &restoreToken, int32_t startTimeoutMs,
                  Session &out, ServiceState &state, std::string &error);

/// Session.Close on @p handle: the desktop stops sharing.
void closeSession(DBus::Connection &bus, const std::string &handle);

/// The index of the stream whose screen shows most of @p area; -1 when
/// none does. A stream without a size counts as the whole desktop.
int32_t streamFor(const std::vector<Portal::Stream> &streams, const Rect &area);

/// ScreenCapture::grab for a Wayland session.
/// Whether the screen-sharing dialog may be shown again (spec 032 T021,
/// contracts/refusal-codes.md rule 2). After the learner refuses it, or the
/// desktop stops sharing, grab() answers "refused" at once and asks nothing
/// until the learner acts again - a capture pressed, Watch started - which
/// the application says through ScreenCapture::askPermission().
struct AskLatch
{
    bool latched = false;

    void refused()
    {
        latched = true;
    }
    void learnerAsked()
    {
        latched = false;
    }
    bool mayAsk() const
    {
        return !latched;
    }
};

/// The learner acted again: the dialog may be shown on the next grab().
void learnerAsked();

Image grab(const Rect &area);
std::string lastError();
ServiceState state();
ServiceChoice choice();

/// The screen stream on a Wayland session (spec 067, screen_stream_x11.cc
/// dispatches here): the same portal session and restore token as grab().
/// streamFollow opens the session (the sharing dialog when the token does
/// not cover it) and picks the shared screen under @p point.
bool streamFollow(ScreenStream::Point point);
std::optional<ScreenStream::Frame> streamNext(uint64_t after, std::chrono::milliseconds wait);
void streamStop();
std::vector<Rect> streamMonitors();

/// From Platform::pump(): release the streams after a quiet spell.
void idle();

/// Release the streams and close the portal session.
void shutdown();

} // namespace Kaiwa::Platform::PortalCapture
