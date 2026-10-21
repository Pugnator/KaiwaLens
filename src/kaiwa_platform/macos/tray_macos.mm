/// @file tray_macos.mm
/// @brief The menu bar icon on macOS (spec 028 T019, research R10): an
/// NSStatusItem, the Mac form of the Windows tray.
///
/// The menu is asked of the application each time it opens, as on Windows,
/// so it is always in the current language and says what is true now; the
/// choice is posted as TrayCommand. Notes go through UserNotifications, and
/// to the log when macOS refuses them or the program runs outside a bundle,
/// where UserNotifications cannot be used at all.

#include "kaiwa/platform/tray.hh"
#include "macos_internal.hh"
#include "macos_strings.hh"

#import <AppKit/AppKit.h>
#import <UserNotifications/UserNotifications.h>

#include <cstdint>
#include <atomic>

#include "logger/log.hpp"

namespace
{
std::function<Kaiwa::Platform::TrayMenu()> g_menu;
std::atomic<bool> g_notesRefused{false};
} // namespace

/// The menu's delegate and every item's target: builds the menu as it opens,
/// and posts the chosen item.
@interface KaiwaTrayMenu : NSObject <NSMenuDelegate>
@end

@implementation KaiwaTrayMenu

- (void)fill:(NSMenu *)menu with:(const std::vector<Kaiwa::Platform::TrayItem> &)items
{
    for (const auto &item : items)
    {
        if (item.separator)
        {
            [menu addItem:[NSMenuItem separatorItem]];
            continue;
        }
        NSMenuItem *entry = [[NSMenuItem alloc] initWithTitle:Kaiwa::Platform::MacOS::toNSString(item.label)
                                                       action:nil
                                                keyEquivalent:@""];
        if (!item.submenu.empty())
        {
            NSMenu *sub = [[NSMenu alloc] initWithTitle:entry.title];
            sub.autoenablesItems = NO;
            [self fill:sub with:item.submenu];
            entry.submenu = sub;
        }
        else
        {
            entry.target = self;
            entry.action = @selector(choose:);
            entry.tag = item.id;
        }
        entry.enabled = item.enabled;
        entry.state = item.checkable && item.checked ? NSControlStateValueOn : NSControlStateValueOff;
        [menu addItem:entry];
    }
}

- (void)menuNeedsUpdate:(NSMenu *)menu
{
    [menu removeAllItems];
    if (g_menu)
    {
        [self fill:menu with:g_menu().items];
    }
}

- (void)choose:(NSMenuItem *)sender
{
    Kaiwa::Platform::post(Kaiwa::Platform::TrayCommand{static_cast<int32_t>(sender.tag)});
}

@end

namespace Kaiwa::Platform
{

namespace
{
NSStatusItem *g_item = nil;
KaiwaTrayMenu *g_delegate = nil;

/// UserNotifications needs a bundle: outside one (build/bin/kaiwa_app) the
/// notification center cannot be created at all.
bool canNotify()
{
    return NSBundle.mainBundle.bundleIdentifier != nil;
}
} // namespace

namespace Tray
{
bool show(const std::string &tooltip, std::function<TrayMenu()> menu)
{
    g_menu = std::move(menu);
    if (g_item == nil)
    {
        g_item = [NSStatusBar.systemStatusBar statusItemWithLength:NSSquareStatusItemLength];
        if (g_item == nil)
        {
            LOG_INFO("Tray: macOS gave no menu bar item\n");
            return false;
        }
        // The application's own icon, at the menu bar's height: the bundle's
        // .icns, or AppKit's generic one outside a bundle.
        NSImage *icon = [NSApp.applicationIconImage copy];
        icon.size = NSMakeSize(18, 18);
        g_item.button.image = icon;
        g_delegate = [[KaiwaTrayMenu alloc] init];
        // The product's name, never translated; a status item's menu does
        // not show its title anyway.
        // NOLINTNEXTLINE(clang-analyzer-optin.osx.cocoa.localizability.NonLocalizedStringChecker)
        NSMenu *items = [[NSMenu alloc] initWithTitle:@"KaiwaLens"];
        items.autoenablesItems = NO;
        items.delegate = g_delegate;
        g_item.menu = items;
    }
    // Registered with the tooltip already in it, as on Windows.
    setTooltip(tooltip);
    return true;
}

void setTooltip(const std::string &tooltip)
{
    if (g_item != nil)
    {
        g_item.button.toolTip = MacOS::toNSString(tooltip);
    }
}

void setActive(bool)
{
    // Stand-in (spec 067 T053): the "on" image is the macOS half's to draw;
    // the tooltip already says the mode is on.
}

void notify(const std::string &title, const std::string &text)
{
    if (!canNotify() || g_notesRefused.load())
    {
        LOG_INFO("Tray: note (not shown{}): {}: {}\n", canNotify() ? ", refused" : ", outside a bundle", title, text);
        return;
    }
    UNUserNotificationCenter *center = UNUserNotificationCenter.currentNotificationCenter;
    NSString *nsTitle = MacOS::toNSString(title);
    NSString *nsText = MacOS::toNSString(text);
    // macOS asks the learner the first time; later calls answer at once.
    [center requestAuthorizationWithOptions:UNAuthorizationOptionAlert
                          completionHandler:^(BOOL granted, NSError *error) {
                            if (!granted)
                            {
                                g_notesRefused.store(true);
                                LOG_INFO("Tray: notes refused ({}): {}: {}\n",
                                         error != nil ? MacOS::fromNSString(error.localizedDescription)
                                                      : std::string("by the learner"),
                                         MacOS::fromNSString(nsTitle), MacOS::fromNSString(nsText));
                                return;
                            }
                            UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
                            content.title = nsTitle;
                            content.body = nsText;
                            UNNotificationRequest *request =
                                [UNNotificationRequest requestWithIdentifier:NSUUID.UUID.UUIDString
                                                                     content:content
                                                                     trigger:nil];
                            [center addNotificationRequest:request withCompletionHandler:nil];
                          }];
}

ServiceState state()
{
    return g_item != nil ? ServiceState::Ready : ServiceState::Unavailable;
}

void remove()
{
    if (g_item != nil)
    {
        [NSStatusBar.systemStatusBar removeStatusItem:g_item];
        g_item = nil;
        g_delegate = nil;
    }
    g_menu = nullptr;
}
} // namespace Tray

ServiceChoice MacOS::trayChoice()
{
    return {"Tray", "status-item", ServiceState::Ready,
            canNotify() ? std::string() : "notes go to the log outside a bundle (UserNotifications needs one)"};
}

} // namespace Kaiwa::Platform
