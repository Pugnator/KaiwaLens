/**
 * @file tst_x11_services.cc
 * @brief The X11 services against a real X server (spec 026 T055).
 *
 * Automation safety (constitution): these run ONLY on a private virtual
 * display the test run owns - `xvfb-run` - and only when that run says so
 * with KAIWA_PRIVATE_X_DISPLAY=1. They capture only a window they painted
 * themselves, and send synthetic keys only after checking that their own
 * window has the focus on that display, stopping otherwise. On a
 * learner's or developer's desktop they skip.
 */

#include <cstdint>
#include <gtest/gtest.h>

#include "kaiwa/platform/capture.hh"
#include "kaiwa/platform/clipboard.hh"
#include "kaiwa/platform/events.hh"
#include "kaiwa/platform/hotkeys.hh"
#include "kaiwa/platform/overlay.hh"
#include "kaiwa/platform/platform.hh"
#include "linux/linux_internal.hh"

#include <GLFW/glfw3.h>
#define GLFW_EXPOSE_NATIVE_X11
#include <GLFW/glfw3native.h>
#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <X11/extensions/XTest.h>
#include <X11/extensions/shape.h>
#include <X11/keysym.h>

#include <chrono>
#include <cstdlib>
#include <optional>
#include <string>
#include <thread>
#include <variant>

using namespace Kaiwa::Platform;

namespace
{
bool privateDisplay()
{
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    const char *flag = std::getenv("KAIWA_PRIVATE_X_DISPLAY");
    // NOLINTNEXTLINE(concurrency-mt-unsafe) tests set variables only on the test thread
    return flag != nullptr && std::string(flag) == "1" && std::getenv("DISPLAY") != nullptr;
}

class X11Services : public ::testing::Test
{
  protected:
    static void SetUpTestSuite()
    {
        if (!privateDisplay())
        {
            return;
        }
        ASSERT_TRUE(init({"KaiwaX11Tests", /*overlay=*/true}));
        ASSERT_EQ(glfwInit(), GLFW_TRUE);
        display_ = XOpenDisplay(nullptr);
        ASSERT_NE(display_, nullptr);
    }
    static void TearDownTestSuite()
    {
        if (display_ != nullptr)
        {
            XCloseDisplay(display_);
            display_ = nullptr;
        }
    }
    void SetUp() override
    {
        if (!privateDisplay())
        {
            GTEST_SKIP() << "only on a private virtual display: run under xvfb-run with KAIWA_PRIVATE_X_DISPLAY=1";
        }
        clearEvents();
    }

    /// A window of the test's own, override-redirect so nothing moves it,
    /// mapped at (@p x, @p y).
    static ::Window ownWindow(int32_t x, int32_t y, int32_t width, int32_t height)
    {
        XSetWindowAttributes attributes{};
        attributes.override_redirect = True;
        attributes.background_pixel = BlackPixel(display_, DefaultScreen(display_));
        const ::Window window = XCreateWindow(
            display_, DefaultRootWindow(display_), x, y, static_cast<uint32_t>(width), static_cast<uint32_t>(height), 0,
            CopyFromParent, InputOutput, nullptr /* CopyFromParent */, CWOverrideRedirect | CWBackPixel, &attributes);
        XMapRaised(display_, window);
        XSync(display_, False);
        return window;
    }

    static Display *display_;
};

Display *X11Services::display_ = nullptr;

/// Wait up to @p ms for an event of type T.
template <typename T> std::optional<T> waitFor(int32_t ms)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(ms);
    while (std::chrono::steady_clock::now() < deadline)
    {
        Event event;
        while (nextEvent(event))
        {
            if (const auto *wanted = std::get_if<T>(&event))
            {
                return *wanted;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    return std::nullopt;
}
} // namespace

TEST_F(X11Services, CaptureReadsWhatIsOnTheScreen)
{
    // Left half red, right half blue, in a window only this test uses.
    const ::Window window = ownWindow(100, 120, 64, 32);
    GC gc = XCreateGC(display_, window, 0, nullptr);
    XSetForeground(display_, gc, 0xff0000);
    XFillRectangle(display_, window, gc, 0, 0, 32, 32);
    XSetForeground(display_, gc, 0x0000ff);
    XFillRectangle(display_, window, gc, 32, 0, 32, 32);
    XSync(display_, False);

    const Image image = ScreenCapture::grab({100, 120, 64, 32});
    XFreeGC(display_, gc);
    XDestroyWindow(display_, window);
    XSync(display_, False);

    ASSERT_FALSE(image.empty()) << ScreenCapture::lastError();
    EXPECT_EQ(image.width, 64);
    EXPECT_EQ(image.height, 32);
    EXPECT_EQ(image.originX, 100);
    EXPECT_EQ(image.originY, 120);
    const auto at = [&](int32_t x, int32_t y)
    {
        return image.pixels.data() + static_cast<std::ptrdiff_t>(y) * image.stride + static_cast<std::ptrdiff_t>(x) * 4;
    };
    // BGRA: red is (0, 0, 255), blue (255, 0, 0), both opaque.
    EXPECT_EQ(at(10, 10)[0], 0);
    EXPECT_EQ(at(10, 10)[2], 255);
    EXPECT_EQ(at(10, 10)[3], 255);
    EXPECT_EQ(at(50, 20)[0], 255);
    EXPECT_EQ(at(50, 20)[2], 0);
}

TEST_F(X11Services, AnAreaOffTheScreenIsRefusedNotBlank)
{
    EXPECT_TRUE(ScreenCapture::grab({-500, -500, 100, 100}).empty());
    EXPECT_FALSE(ScreenCapture::lastError().empty());
}

TEST_F(X11Services, AGrabbedComboArrivesAsAHotkey)
{
    // Our own window, focused - and checked to be, or no key is sent.
    const ::Window window = ownWindow(10, 10, 50, 50);
    XSetInputFocus(display_, window, RevertToParent, CurrentTime);
    XSync(display_, False);
    ::Window focused = 0;
    int32_t revert = 0;
    XGetInputFocus(display_, &focused, &revert);
    ASSERT_EQ(focused, window) << "the test's window does not have the focus: no synthetic key is sent";

    Hotkeys::start();
    const auto combo = parseCombo("Ctrl+Alt+K");
    ASSERT_TRUE(combo.has_value());
    ASSERT_TRUE(Hotkeys::bind(7, *combo)) << Hotkeys::lastRefusal();

    const auto key = [&](KeySym sym, bool down)
    { XTestFakeKeyEvent(display_, XKeysymToKeycode(display_, sym), down ? True : False, CurrentTime); };
    key(XK_Control_L, true);
    key(XK_Alt_L, true);
    key(XK_k, true);
    key(XK_k, false);
    key(XK_Alt_L, false);
    key(XK_Control_L, false);
    XSync(display_, False);

    const auto pressed = waitFor<HotkeyPressed>(2000);
    ASSERT_TRUE(pressed.has_value()) << "no HotkeyPressed within 2 s";
    EXPECT_EQ(pressed->id, 7);
    EXPECT_EQ(pressed->source, HotkeySource::Grab);

    Hotkeys::unbind(7);
    XDestroyWindow(display_, window);
    XSync(display_, False);
}

TEST_F(X11Services, AComboAnotherClientHoldsIsRefusedByName)
{
    Hotkeys::start();
    // Another client - the test's own connection - takes Ctrl+Alt+J first.
    const KeyCode j = XKeysymToKeycode(display_, XK_j);
    XGrabKey(display_, j, ControlMask | Mod1Mask, DefaultRootWindow(display_), True, GrabModeAsync, GrabModeAsync);
    XSync(display_, False);

    const auto combo = parseCombo("Ctrl+Alt+J");
    ASSERT_TRUE(combo.has_value());
    EXPECT_FALSE(Hotkeys::bind(8, *combo));
    EXPECT_NE(Hotkeys::lastRefusal().find("Ctrl+Alt+J"), std::string::npos) << Hotkeys::lastRefusal();

    XUngrabKey(display_, j, ControlMask | Mod1Mask, DefaultRootWindow(display_));
    XSync(display_, False);
    // Released: now it can be had.
    EXPECT_TRUE(Hotkeys::bind(8, *combo)) << Hotkeys::lastRefusal();
    Hotkeys::unbind(8);
}

TEST_F(X11Services, TheInputRegionIsTheShapeTheServerKeeps)
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(200, 100, "input region", nullptr, nullptr);
    ASSERT_NE(window, nullptr);
    Overlay::setInputRegion(window, {{0, 0, 40, 20}, {100, 50, 30, 30}});

    Display *glfw = glfwGetX11Display();
    int32_t count = 0;
    int32_t ordering = 0;
    XRectangle *rects = XShapeGetRectangles(glfw, glfwGetX11Window(window), ShapeInput, &count, &ordering);
    ASSERT_EQ(count, 2);
    EXPECT_EQ(rects[0].x, 0);
    EXPECT_EQ(rects[0].width, 40);
    EXPECT_EQ(rects[1].x, 100);
    EXPECT_EQ(rects[1].y, 50);
    XFree(rects);

    // Nothing takes clicks: an empty shape, every click passes through.
    Overlay::setInputRegion(window, {});
    rects = XShapeGetRectangles(glfw, glfwGetX11Window(window), ShapeInput, &count, &ordering);
    EXPECT_EQ(count, 0);
    if (rects != nullptr)
    {
        XFree(rects);
    }
    glfwDestroyWindow(window);
}

TEST_F(X11Services, ATopmostWindowAsksToBeAbove)
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *window = glfwCreateWindow(100, 100, "above", nullptr, nullptr);
    ASSERT_NE(window, nullptr);
    Overlay::configure(window, {/*topmost=*/true, /*noActivate=*/true, /*toolWindow=*/true});

    Display *glfw = glfwGetX11Display();
    Atom type = None;
    int32_t format = 0;
    unsigned long count = 0;
    unsigned long after = 0;
    Atom *states = nullptr;
    ASSERT_EQ(XGetWindowProperty(glfw, glfwGetX11Window(window), XInternAtom(glfw, "_NET_WM_STATE", False), 0, 32,
                                 False, XA_ATOM, &type, &format, &count, &after, reinterpret_cast<uint8_t **>(&states)),
              Success);
    bool above = false;
    bool skipTaskbar = false;
    for (std::size_t i = 0; i < count; ++i)
    {
        above = above || states[i] == XInternAtom(glfw, "_NET_WM_STATE_ABOVE", False);
        skipTaskbar = skipTaskbar || states[i] == XInternAtom(glfw, "_NET_WM_STATE_SKIP_TASKBAR", False);
    }
    if (states != nullptr)
    {
        XFree(states);
    }
    EXPECT_TRUE(above);
    EXPECT_TRUE(skipTaskbar);

    // And it will not take the focus when shown.
    XWMHints *hints = XGetWMHints(glfw, glfwGetX11Window(window));
    ASSERT_NE(hints, nullptr);
    EXPECT_TRUE((hints->flags & InputHint) != 0);
    EXPECT_EQ(hints->input, False);
    XFree(hints);
    glfwDestroyWindow(window);
}

// Overlay::framed reads the frame back from the window's own properties -
// what the word card's interface test asks since 2026-09-30, on every system
// (sweep 2026-09-30, F13). A window configured as an overlay keeps the frame
// GLFW gave it; one made without a frame or a resize border is not framed.
TEST_F(X11Services, AFramedWindowIsReadBackFromItsProperties)
{
    glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    GLFWwindow *card = glfwCreateWindow(300, 200, "framed", nullptr, nullptr);
    ASSERT_NE(card, nullptr);
    Overlay::configure(card, {/*topmost=*/true, /*noActivate=*/false, /*toolWindow=*/true});
    EXPECT_TRUE(Overlay::framed(card));

    glfwSetWindowAttrib(card, GLFW_DECORATED, GLFW_FALSE);
    EXPECT_FALSE(Overlay::framed(card)) << "no title bar";
    glfwSetWindowAttrib(card, GLFW_DECORATED, GLFW_TRUE);
    EXPECT_TRUE(Overlay::framed(card));

    glfwSetWindowAttrib(card, GLFW_RESIZABLE, GLFW_FALSE);
    EXPECT_FALSE(Overlay::framed(card)) << "no resize border";
    glfwDestroyWindow(card);
    glfwDefaultWindowHints();
}

// Spec 032 T018 (spec 026 T084): another program's copy - the test's own
// connection taking CLIPBOARD - arrives as ClipboardChanged within a second,
// as Windows' listener reports it. pump() moves it to the queue.
TEST_F(X11Services, AnotherClientsCopyArrivesAsClipboardChanged)
{
    Clipboard::watch(true);
    ASSERT_EQ(Clipboard::state(), ServiceState::Ready);
    clearEvents();

    const ::Window owner = ownWindow(10, 10, 4, 4);
    const Atom clipboard = XInternAtom(display_, "CLIPBOARD", False);
    XSetSelectionOwner(display_, clipboard, owner, CurrentTime);
    XSync(display_, False);

    bool arrived = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(1000);
    while (!arrived && std::chrono::steady_clock::now() < deadline)
    {
        pump();
        Event event;
        while (nextEvent(event))
        {
            arrived = arrived || std::holds_alternative<ClipboardChanged>(event);
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
    }
    EXPECT_TRUE(arrived) << "no ClipboardChanged within a second of another client's copy";
    XDestroyWindow(display_, owner);
    XSync(display_, False);
    Clipboard::watch(false);
}

// Spec 032 T013 (spec 026 T071): the X server's release, as XWayland numbers
// itself, for the session report a bug report starts with.
TEST_F(X11Services, SessionReportNamesTheXServerRelease)
{
    const std::string release = Linux::xServerRelease();
    ASSERT_FALSE(release.empty());
    // Xvfb is X.Org's: digits and dots, at least one dot.
    EXPECT_NE(release.find('.'), std::string::npos) << release;
    EXPECT_EQ(release.find_first_not_of("0123456789."), std::string::npos) << release;
}
