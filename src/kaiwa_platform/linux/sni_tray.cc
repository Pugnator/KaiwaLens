/// @file sni_tray.cc
/// @brief The tray on Linux (spec 026 T063, research R8): a
/// StatusNotifierItem with the application's icon and tooltip, and its
/// menu as com.canonical.dbusmenu, built from the same TrayMenu the
/// Windows tray draws. Notifications go to org.freedesktop.Notifications.
///
/// KDE hosts these natively; Ubuntu's GNOME through its AppIndicator
/// extension. Where no StatusNotifierWatcher answers (Fedora's GNOME as
/// installed) show() says so, and the application offers the same menu in
/// a window of its own (T064).
///
/// Everything runs on the main thread: calls from the desktop are
/// dispatched by Platform::pump(), so the menu provider is asked there,
/// as on Windows.

#include "kaiwa/platform/session.hh"
#include "kaiwa/platform/platform.hh"
#include "kaiwa/platform/tray.hh"
#include "dbus.hh"
#include "icon_embedded.hh"
#include "linux_internal.hh"

#include "logger/log.hpp"

#include <cstdint>
#include <cmath>
#include <map>
#include <unistd.h>

namespace Kaiwa::Platform
{

namespace
{
constexpr const char *kItemPath = "/StatusNotifierItem";
constexpr const char *kMenuPath = "/MenuBar";
constexpr const char *kItemInterface = "org.kde.StatusNotifierItem";
constexpr const char *kMenuInterface = "com.canonical.dbusmenu";
constexpr const char *kWatcher = "org.kde.StatusNotifierWatcher";

/// One menu entry with the id dbusmenu knows it by (0 is the root).
struct Node
{
    TrayItem item; ///< its submenu left empty: children are ids here
    std::vector<std::int32_t> children;
};

struct State
{
    DBus::Connection *bus = nullptr;
    std::string name;
    std::string tooltip;
    std::function<TrayMenu()> provider;
    std::map<std::int32_t, Node> nodes;
    std::uint32_t revision = 1;
    bool shown = false;
    bool active = false; ///< a mode is on: the icon carries a dot (spec 067 T053)
    std::string reason = "not shown yet";
};

State &tray()
{
    static State s;
    return s;
}

/// The model as dbusmenu nodes, ids in depth-first order from 1.
std::map<std::int32_t, Node> flatten(const TrayMenu &menu)
{
    std::map<std::int32_t, Node> nodes;
    std::int32_t next = 1;
    std::function<std::vector<std::int32_t>(const std::vector<TrayItem> &)> add =
        [&](const std::vector<TrayItem> &items)
    {
        std::vector<std::int32_t> ids;
        for (const TrayItem &item : items)
        {
            const std::int32_t id = next++;
            Node node;
            node.item = item;
            node.item.submenu.clear();
            nodes[id] = node;
            nodes[id].children = add(item.submenu);
            ids.push_back(id);
        }
        return ids;
    };
    nodes[0].children = add(menu.items);
    return nodes;
}

bool sameLayout(const std::map<std::int32_t, Node> &a, const std::map<std::int32_t, Node> &b)
{
    if (a.size() != b.size())
    {
        return false;
    }
    for (const auto &[id, node] : a)
    {
        const auto other = b.find(id);
        if (other == b.end() || other->second.children != node.children ||
            other->second.item.label != node.item.label || other->second.item.enabled != node.item.enabled ||
            other->second.item.checked != node.item.checked || other->second.item.separator != node.item.separator ||
            other->second.item.id != node.item.id)
        {
            return false;
        }
    }
    return true;
}

void writeProperties(DBus::Writer &w, const Node &node, std::int32_t id)
{
    w.array("{sv}",
            [&](DBus::Writer &props)
            {
                if (id == 0)
                {
                    props.entry("children-display", "s", [](DBus::Writer &v) { v.str("submenu"); });
                    return;
                }
                const TrayItem &item = node.item;
                if (item.separator)
                {
                    props.entry("type", "s", [](DBus::Writer &v) { v.str("separator"); });
                    return;
                }
                props.entry("label", "s", [&](DBus::Writer &v) { v.str(item.label); });
                props.entry("enabled", "b", [&](DBus::Writer &v) { v.boolean(item.enabled); });
                if (item.checkable)
                {
                    props.entry("toggle-type", "s", [](DBus::Writer &v) { v.str("checkmark"); });
                    props.entry("toggle-state", "i", [&](DBus::Writer &v) { v.i32(item.checked ? 1 : 0); });
                }
                if (!node.children.empty())
                {
                    props.entry("children-display", "s", [](DBus::Writer &v) { v.str("submenu"); });
                }
            });
}

void writeLayout(DBus::Writer &w, std::int32_t id, int32_t depth)
{
    const auto &nodes = tray().nodes;
    const auto found = nodes.find(id);
    if (found == nodes.end())
    {
        return;
    }
    w.structure(
        [&](DBus::Writer &s)
        {
            s.i32(id);
            writeProperties(s, found->second, id);
            s.array("v",
                    [&](DBus::Writer &children)
                    {
                        if (depth == 0)
                        {
                            return;
                        }
                        for (const std::int32_t child : found->second.children)
                        {
                            children.variant("(ia{sv}av)", [&](DBus::Writer &v) { writeLayout(v, child, depth - 1); });
                        }
                    });
        });
}

/// Ask the application for its menu, as it is now; true when it changed.
bool refreshMenu()
{
    State &s = tray();
    auto nodes = flatten(s.provider ? s.provider() : TrayMenu{});
    if (sameLayout(nodes, s.nodes))
    {
        return false;
    }
    s.nodes = std::move(nodes);
    ++s.revision;
    return true;
}

void emitLayoutUpdated()
{
    State &s = tray();
    if (s.bus == nullptr)
    {
        return; // not published: nobody to tell
    }
    DBus::Message signal = DBus::Message::signal(kMenuPath, kMenuInterface, "LayoutUpdated");
    DBus::Writer(signal.get()).u32(s.revision).i32(0);
    s.bus->send(signal);
}

/// A filled dot in the lower right corner of ARGB32 @p pixels (a square of
/// @p size), green with a light ring so it shows on a dark and a light panel.
void paintDot(std::vector<std::uint8_t> &pixels, std::int32_t size)
{
    const float radius = static_cast<float>(size) * 0.22f;
    const float cx = static_cast<float>(size) - radius - 1.0f;
    const float cy = cx;
    for (std::int32_t y = 0; y < size; ++y)
    {
        for (std::int32_t x = 0; x < size; ++x)
        {
            const float dx = static_cast<float>(x) + 0.5f - cx;
            const float dy = static_cast<float>(y) + 0.5f - cy;
            const float distance = std::sqrt(dx * dx + dy * dy);
            std::uint8_t *p = &pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(size) +
                                       static_cast<std::size_t>(x)) *
                                      4];
            if (distance <= radius * 0.72f)
            {
                p[0] = 255, p[1] = 46, p[2] = 204, p[3] = 113; // A, R, G, B: green
            }
            else if (distance <= radius)
            {
                p[0] = 255, p[1] = 245, p[2] = 245, p[3] = 245; // the ring
            }
        }
    }
}

std::vector<std::uint8_t> argb(const Icon::EmbeddedIcon &icon)
{
    // ARGB32 in network byte order, as the StatusNotifierItem spec has it.
    const auto pixels = static_cast<std::size_t>(icon.size) * static_cast<std::size_t>(icon.size);
    std::vector<std::uint8_t> out(pixels * 4);
    for (std::size_t i = 0; i < pixels; ++i)
    {
        out[i * 4 + 0] = icon.rgba[i * 4 + 3];
        out[i * 4 + 1] = icon.rgba[i * 4 + 0];
        out[i * 4 + 2] = icon.rgba[i * 4 + 1];
        out[i * 4 + 3] = icon.rgba[i * 4 + 2];
    }
    if (tray().active)
    {
        paintDot(out, icon.size);
    }
    return out;
}

void writePixmaps(DBus::Writer &w)
{
    w.array("(iiay)",
            [](DBus::Writer &pixmaps)
            {
                for (std::size_t i = 0; i < Icon::kEmbeddedIconCount; ++i)
                {
                    const auto &icon = Icon::kEmbeddedIcons[i];
                    pixmaps.structure([&](DBus::Writer &p) { p.i32(icon.size).i32(icon.size).bytes(argb(icon)); });
                }
            });
}

/// One StatusNotifierItem property, as a variant.
bool writeItemProperty(DBus::Writer &w, const std::string &name)
{
    const State &s = tray();
    if (name == "Category")
    {
        w.variant("s", [](DBus::Writer &v) { v.str("ApplicationStatus"); });
    }
    else if (name == "Id")
    {
        w.variant("s", [](DBus::Writer &v) { v.str(Linux::appId()); });
    }
    else if (name == "Title")
    {
        w.variant("s", [&](DBus::Writer &v) { v.str(s.tooltip); });
    }
    else if (name == "Status")
    {
        w.variant("s", [](DBus::Writer &v) { v.str("Active"); });
    }
    else if (name == "WindowId")
    {
        w.variant("i", [](DBus::Writer &v) { v.i32(0); });
    }
    else if (name == "IconName" || name == "OverlayIconName" || name == "AttentionIconName" ||
             name == "AttentionMovieName" || name == "IconThemePath")
    {
        w.variant("s", [](DBus::Writer &v) { v.str(""); });
    }
    else if (name == "IconPixmap")
    {
        w.variant("a(iiay)", [](DBus::Writer &v) { writePixmaps(v); });
    }
    else if (name == "OverlayIconPixmap" || name == "AttentionIconPixmap")
    {
        w.variant("a(iiay)", [](DBus::Writer &v) { v.array("(iiay)", [](DBus::Writer &) {}); });
    }
    else if (name == "ToolTip")
    {
        w.variant("(sa(iiay)ss)",
                  [&](DBus::Writer &v)
                  {
                      v.structure(
                          [&](DBus::Writer &t)
                          {
                              t.str("");
                              t.array("(iiay)", [](DBus::Writer &) {});
                              t.str(s.tooltip).str("");
                          });
                  });
    }
    else if (name == "ItemIsMenu")
    {
        w.variant("b", [](DBus::Writer &v) { v.boolean(true); });
    }
    else if (name == "Menu")
    {
        w.variant("o", [](DBus::Writer &v) { v.objectPath(kMenuPath); });
    }
    else
    {
        return false;
    }
    return true;
}

const std::vector<std::string> kItemProperties = {"Category",
                                                  "Id",
                                                  "Title",
                                                  "Status",
                                                  "WindowId",
                                                  "IconName",
                                                  "IconPixmap",
                                                  "OverlayIconName",
                                                  "OverlayIconPixmap",
                                                  "AttentionIconName",
                                                  "AttentionIconPixmap",
                                                  "AttentionMovieName",
                                                  "ToolTip",
                                                  "ItemIsMenu",
                                                  "Menu"};

bool reply(DBusMessage *call, const std::function<void(DBus::Writer &)> &body)
{
    DBus::Message answer = DBus::Message::methodReturn(call);
    DBus::Writer w(answer.get());
    body(w);
    tray().bus->send(answer);
    return true;
}

bool onItem(DBusMessage *call)
{
    const std::string interface = dbus_message_get_interface(call) ? dbus_message_get_interface(call) : "";
    const std::string member = dbus_message_get_member(call) ? dbus_message_get_member(call) : "";
    if (interface == "org.freedesktop.DBus.Properties" && member == "Get")
    {
        DBus::Reader args(call);
        args.skip();
        const std::string property = args.str();
        DBus::Message answer = DBus::Message::methodReturn(call);
        DBus::Writer w(answer.get());
        if (!writeItemProperty(w, property))
        {
            tray().bus->send(DBus::Message::error(call, DBUS_ERROR_UNKNOWN_PROPERTY, property));
            return true;
        }
        tray().bus->send(answer);
        return true;
    }
    if (interface == "org.freedesktop.DBus.Properties" && member == "GetAll")
    {
        return reply(call,
                     [](DBus::Writer &w)
                     {
                         w.array("{sv}",
                                 [](DBus::Writer &props)
                                 {
                                     for (const auto &name : kItemProperties)
                                     {
                                         props.open(DBUS_TYPE_DICT_ENTRY, nullptr,
                                                    [&](DBus::Writer &e)
                                                    {
                                                        e.str(name);
                                                        writeItemProperty(e, name);
                                                    });
                                     }
                                 });
                     });
    }
    if (interface == kItemInterface || interface.empty())
    {
        // Activate, SecondaryActivate, ContextMenu, Scroll: ItemIsMenu is
        // true, so hosts open the menu themselves; nothing else to do.
        return reply(call, [](DBus::Writer &) {});
    }
    return false;
}

bool onMenu(DBusMessage *call)
{
    State &s = tray();
    const std::string interface = dbus_message_get_interface(call) ? dbus_message_get_interface(call) : "";
    const std::string member = dbus_message_get_member(call) ? dbus_message_get_member(call) : "";
    if (interface == "org.freedesktop.DBus.Properties")
    {
        const auto value = [&](DBus::Writer &w, const std::string &name)
        {
            if (name == "Version")
            {
                w.variant("u", [](DBus::Writer &v) { v.u32(3); });
            }
            else if (name == "TextDirection")
            {
                w.variant("s", [](DBus::Writer &v) { v.str("ltr"); });
            }
            else if (name == "Status")
            {
                w.variant("s", [](DBus::Writer &v) { v.str("normal"); });
            }
            else
            {
                w.variant("as", [](DBus::Writer &v) { v.strings({}); });
            }
        };
        if (member == "Get")
        {
            DBus::Reader args(call);
            args.skip();
            const std::string name = args.str();
            return reply(call, [&](DBus::Writer &w) { value(w, name); });
        }
        return reply(call,
                     [&](DBus::Writer &w)
                     {
                         w.array("{sv}",
                                 [&](DBus::Writer &props)
                                 {
                                     for (const char *name : {"Version", "TextDirection", "Status", "IconThemePath"})
                                     {
                                         props.open(DBUS_TYPE_DICT_ENTRY, nullptr,
                                                    [&](DBus::Writer &e)
                                                    {
                                                        e.str(name);
                                                        value(e, name);
                                                    });
                                     }
                                 });
                     });
    }
    if (member == "GetLayout")
    {
        DBus::Reader args(call);
        const std::int32_t parent = args.i32();
        const std::int32_t depth = args.i32();
        if (parent == 0)
        {
            refreshMenu();
        }
        return reply(call,
                     [&](DBus::Writer &w)
                     {
                         w.u32(s.revision);
                         writeLayout(w, parent, depth < 0 ? 64 : depth);
                     });
    }
    if (member == "GetGroupProperties")
    {
        DBus::Reader args(call);
        DBus::Reader ids = args.recurse();
        std::vector<std::int32_t> wanted;
        while (!ids.atEnd())
        {
            wanted.push_back(ids.i32());
        }
        return reply(call,
                     [&](DBus::Writer &w)
                     {
                         w.array("(ia{sv})",
                                 [&](DBus::Writer &items)
                                 {
                                     for (const std::int32_t id : wanted)
                                     {
                                         const auto found = s.nodes.find(id);
                                         if (found == s.nodes.end())
                                         {
                                             continue;
                                         }
                                         items.structure(
                                             [&](DBus::Writer &item)
                                             {
                                                 item.i32(id);
                                                 writeProperties(item, found->second, id);
                                             });
                                     }
                                 });
                     });
    }
    if (member == "Event" || member == "EventGroup")
    {
        const auto handle = [&](std::int32_t id, const std::string &event)
        {
            const auto found = s.nodes.find(id);
            if (event == "clicked" && found != s.nodes.end() && id != 0 && !found->second.item.separator &&
                found->second.item.enabled)
            {
                LOG_INFO("Tray: menu item {} chosen\n", found->second.item.id);
                post(TrayCommand{found->second.item.id});
            }
        };
        DBus::Reader args(call);
        if (member == "Event")
        {
            const std::int32_t id = args.i32();
            handle(id, args.str());
            return reply(call, [](DBus::Writer &) {});
        }
        DBus::Reader events = args.recurse();
        while (!events.atEnd())
        {
            DBus::Reader event = events.recurse();
            const std::int32_t id = event.i32();
            handle(id, event.str());
        }
        return reply(call, [](DBus::Writer &w) { w.array("i", [](DBus::Writer &) {}); });
    }
    if (member == "AboutToShow")
    {
        // The menu is about to open: it says what is true now.
        const bool changed = refreshMenu();
        if (changed)
        {
            emitLayoutUpdated();
        }
        return reply(call, [&](DBus::Writer &w) { w.boolean(changed); });
    }
    if (member == "AboutToShowGroup")
    {
        if (refreshMenu())
        {
            emitLayoutUpdated();
        }
        return reply(call,
                     [](DBus::Writer &w)
                     {
                         w.array("i", [](DBus::Writer &) {});
                         w.array("i", [](DBus::Writer &) {});
                     });
    }
    return false;
}

bool registerWithWatcher()
{
    State &s = tray();
    DBus::Message request =
        DBus::Message::methodCall(kWatcher, "/StatusNotifierWatcher", kWatcher, "RegisterStatusNotifierItem");
    DBus::Writer(request.get()).str(s.name);
    if (!s.bus->call(request, 2000))
    {
        s.reason = "the tray host refused the icon: " + s.bus->lastError();
        return false;
    }
    return true;
}
} // namespace

namespace Tray
{
bool show(const std::string &tooltip, std::function<TrayMenu()> menu)
{
    State &s = tray();
    s.tooltip = tooltip;
    s.provider = std::move(menu);
    s.bus = DBus::Connection::session();
    if (s.bus == nullptr)
    {
        s.reason = "no session bus";
        LOG_INFO("Tray: {}\n", s.reason);
        return false;
    }
    if (!s.bus->nameHasOwner(kWatcher))
    {
        s.reason = Refusal::withCode(
            Refusal::NoTray,
            "no tray on this desktop (no StatusNotifierWatcher; on GNOME, the AppIndicator extension)");
        LOG_INFO("Tray: {}\n", s.reason);
        return false;
    }
    s.name = "org.kde.StatusNotifierItem-" + std::to_string(::getpid()) + "-1";
    if (!s.bus->requestName(s.name) || !s.bus->exportObject(kItemPath, onItem) ||
        !s.bus->exportObject(kMenuPath, onMenu))
    {
        s.reason = "cannot publish the tray icon: " + s.bus->lastError();
        LOG_INFO("Tray: {}\n", s.reason);
        return false;
    }
    refreshMenu();
    if (!registerWithWatcher())
    {
        LOG_INFO("Tray: {}\n", s.reason);
        return false;
    }
    // A tray host that restarts (a shell reload) forgets its icons: put
    // ours back when the watcher's name gets a new owner.
    s.bus->addMatch("type='signal',interface='org.freedesktop.DBus',member='NameOwnerChanged',arg0='" +
                        std::string(kWatcher) + "'",
                    [](DBusMessage *signal)
                    {
                        DBus::Reader args(signal);
                        args.skip();
                        args.skip();
                        if (tray().shown && !args.str().empty())
                        {
                            LOG_INFO("Tray: the tray host came back; showing the icon again\n");
                            registerWithWatcher();
                        }
                        return true;
                    });
    s.shown = true;
    s.reason.clear();
    LOG_INFO("Tray: StatusNotifierItem {}\n", s.name);
    return true;
}

void setTooltip(const std::string &tooltip)
{
    State &s = tray();
    if (tooltip == s.tooltip)
    {
        return;
    }
    s.tooltip = tooltip;
    if (s.shown)
    {
        s.bus->send(DBus::Message::signal(kItemPath, kItemInterface, "NewToolTip"));
        s.bus->send(DBus::Message::signal(kItemPath, kItemInterface, "NewTitle"));
    }
}

void setActive(bool active)
{
    State &s = tray();
    if (active == s.active)
    {
        return;
    }
    s.active = active;
    if (s.shown)
    {
        // The host asks for IconPixmap again.
        s.bus->send(DBus::Message::signal(kItemPath, kItemInterface, "NewIcon"));
    }
}

void notify(const std::string &title, const std::string &text)
{
    DBus::Connection *bus = DBus::Connection::session();
    if (bus == nullptr)
    {
        LOG_INFO("Tray: notification not shown (no session bus) - {}: {}\n", title, text);
        return;
    }
    DBus::Message request = DBus::Message::methodCall("org.freedesktop.Notifications", "/org/freedesktop/Notifications",
                                                      "org.freedesktop.Notifications", "Notify");
    DBus::Writer w(request.get());
    w.str(title).u32(0).str("").str(title).str(text);
    w.strings({});
    w.array("{sv}", [](DBus::Writer &) {});
    w.i32(-1);
    bus->send(request); // the id it answers with is not needed
}

ServiceState state()
{
    return tray().shown ? ServiceState::Ready : ServiceState::Unavailable;
}

void remove()
{
    State &s = tray();
    if (!s.shown)
    {
        return;
    }
    s.bus->unexportObject(kItemPath);
    s.bus->unexportObject(kMenuPath);
    s.bus->releaseName(s.name);
    s.shown = false;
    s.reason = "removed";
}
} // namespace Tray

ServiceChoice Linux::trayChoice()
{
    const State &s = tray();
    return {"Tray", "sni", Tray::state(), s.shown ? "" : s.reason};
}

/// Calls from the desktop, answered from pump() on the main thread.
void Linux::dispatchSessionBus()
{
    if (DBus::Connection *bus = DBus::Connection::session(); bus != nullptr)
    {
        bus->dispatch();
    }
}

} // namespace Kaiwa::Platform
