/// @file overlay_macos.mm
/// @brief Windows over other applications on macOS (spec 028 T035, research
/// R9): the popups, the card, the capture overlay.
///
/// - Above everything, on every Space: the status window level, and the
///   collection behaviour that lets a window join every Space and sit over a
///   full-screen application - a video in its own Space [H].
/// - No focus taken: a GLFW window can always become key, so a window that
///   must never take the keyboard gets a subclass, made once at run time,
///   that answers no; it adds no fields, so the swap is safe. Shown with
///   orderFrontRegardless, never made key. The card is the exception: the
///   application turns noActivate off while a word is pinned, and the window
///   may become key then.
/// - Click-through between popups: macOS has no per-region click-through.
///   Each frame the window ignores the mouse unless the pointer is over the
///   input region, as Windows follows the pointer (updateInputRegion). The
///   pointer is NSEvent.mouseLocation, which needs no permission.

#include "kaiwa/platform/input_region.hh"
#include "kaiwa/platform/overlay.hh"
#include "macos_internal.hh"

#import <AppKit/AppKit.h>
#import <objc/runtime.h>

#define GLFW_EXPOSE_NATIVE_COCOA
#include <GLFW/glfw3.h>
#include <GLFW/glfw3native.h>

#include <map>

namespace
{
/// The associated object that says "never key" (its address is the key).
char kNoActivate = 0;

BOOL mayBecomeKey(id self, SEL)
{
    NSNumber *never = objc_getAssociatedObject(self, &kNoActivate);
    return never == nil || !never.boolValue;
}

/// @p base with canBecomeKeyWindow and canBecomeMainWindow answering from
/// the window's own flag; one subclass per base class, made the first time.
Class keylessClassFor(Class base)
{
    NSString *name = [@"KaiwaKeyless" stringByAppendingString:NSStringFromClass(base)];
    Class made = NSClassFromString(name);
    if (made == nil)
    {
        made = objc_allocateClassPair(base, name.UTF8String, 0);
        const char *types = [[NSString stringWithFormat:@"%s@:", @encode(BOOL)] UTF8String];
        class_addMethod(made, @selector(canBecomeKeyWindow), reinterpret_cast<IMP>(&mayBecomeKey), types);
        class_addMethod(made, @selector(canBecomeMainWindow), reinterpret_cast<IMP>(&mayBecomeKey), types);
        objc_registerClassPair(made);
    }
    return made;
}

NSWindow *native(GLFWwindow *window)
{
    return window != nullptr ? static_cast<NSWindow *>(glfwGetCocoaWindow(window)) : nil;
}

std::map<GLFWwindow *, Kaiwa::Platform::InputRegion> g_regions;

/// Whether the pointer is over @p region, in @p ns's coordinates: points
/// from the top-left corner, as GLFW and the application count.
bool pointerInside(NSWindow *ns, const Kaiwa::Platform::InputRegion &region)
{
    const NSPoint at = NSEvent.mouseLocation;
    const NSRect frame = ns.frame;
    const double x = at.x - frame.origin.x;
    const double y = NSMaxY(frame) - at.y;
    for (const auto &rect : region.rects())
    {
        if (x >= rect.x && x < rect.x + rect.width && y >= rect.y && y < rect.y + rect.height)
        {
            return true;
        }
    }
    return false;
}
} // namespace

namespace Kaiwa::Platform
{

namespace Overlay
{
void configure(GLFWwindow *window, const Style &style)
{
    NSWindow *ns = native(window);
    if (ns == nil)
    {
        return;
    }
    if (style.topmost)
    {
        ns.level = NSStatusWindowLevel;
        ns.collectionBehavior = NSWindowCollectionBehaviorCanJoinAllSpaces |
                                NSWindowCollectionBehaviorFullScreenAuxiliary |
                                NSWindowCollectionBehaviorStationary | NSWindowCollectionBehaviorIgnoresCycle;
    }
    else if (style.toolWindow)
    {
        ns.collectionBehavior |= NSWindowCollectionBehaviorIgnoresCycle; // out of the ⌘` cycle
    }
    ns.hidesOnDeactivate = NO; // KaiwaLens is never the active application while a video plays
    if (![NSStringFromClass(object_getClass(ns)) hasPrefix:@"KaiwaKeyless"])
    {
        object_setClass(ns, keylessClassFor(object_getClass(ns)));
    }
    setNoActivate(window, style.noActivate);
}

void setNoActivate(GLFWwindow *window, bool on)
{
    if (NSWindow *ns = native(window); ns != nil)
    {
        objc_setAssociatedObject(ns, &kNoActivate, @(on), OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
}

void setInputRegion(GLFWwindow *window, const std::vector<Rect> &rects)
{
    NSWindow *ns = native(window);
    if (ns == nil)
    {
        return;
    }
    auto &region = g_regions[window];
    region.set(rects);
    if (region.passesEverything())
    {
        ns.ignoresMouseEvents = YES;
    }
}

void updateInputRegion(GLFWwindow *window)
{
    NSWindow *ns = native(window);
    const auto found = g_regions.find(window);
    if (ns == nil || found == g_regions.end())
    {
        return;
    }
    // Set only on a change: the property is cheap, but a click that lands
    // while it flips is decided by the value at that moment [H].
    const BOOL ignore = found->second.passesEverything() || !pointerInside(ns, found->second);
    if (ns.ignoresMouseEvents != ignore)
    {
        ns.ignoresMouseEvents = ignore;
    }
}

void raise(GLFWwindow *window)
{
    if (NSWindow *ns = native(window); ns != nil && ns.visible)
    {
        [ns orderFrontRegardless];
    }
}

void show(GLFWwindow *window)
{
    if (NSWindow *ns = native(window); ns != nil)
    {
        // Through GLFW first, so its idea of "visible" stays right; then to
        // the front without activating KaiwaLens.
        glfwShowWindow(window);
        [ns orderFrontRegardless];
    }
}

void hide(GLFWwindow *window)
{
    if (window != nullptr)
    {
        glfwHideWindow(window);
    }
}

bool isForeground(GLFWwindow *window)
{
    NSWindow *ns = native(window);
    return ns != nil && ns.keyWindow && NSApp.active;
}
} // namespace Overlay

ServiceChoice MacOS::overlayChoice()
{
    return {"Overlay", "nswindow", ServiceState::Ready, {}};
}

} // namespace Kaiwa::Platform
