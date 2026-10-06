/// @file dbus.hh
/// @brief A small wrapper over libdbus-1 (spec 026 T057, research R7):
/// connections, method calls with a timeout, exported objects, signals,
/// and non-blocking dispatch from Platform::pump().
///
/// Only what the tray, the notifications, the portals and logind need.
/// libdbus is bundled into the packages (it is not on the AppImage
/// excludelist); GLib's D-Bus would have brought a main loop to pump.
#pragma once

#include <dbus/dbus.h>

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Kaiwa::Platform::DBus
{

/// A message, reference-counted.
class Message
{
  public:
    Message() = default;
    /// Takes ownership of one reference to @p message; nullptr is an empty
    /// Message (shared_ptr would call the deleter on it, and libdbus
    /// asserts on a null unref).
    explicit Message(DBusMessage *message)
    {
        if (message != nullptr)
        {
            message_.reset(message, &dbus_message_unref);
        }
    }
    static Message methodCall(const char *destination, const char *path, const char *interface, const char *method);
    static Message signal(const char *path, const char *interface, const char *name);
    static Message methodReturn(DBusMessage *call);
    static Message error(DBusMessage *call, const char *name, const std::string &text);

    DBusMessage *get() const
    {
        return message_.get();
    }
    explicit operator bool() const
    {
        return message_ != nullptr;
    }

  private:
    std::shared_ptr<DBusMessage> message_;
};

/// Appends values to a message or to a container inside one.
class Writer
{
  public:
    explicit Writer(DBusMessage *message);
    explicit Writer(DBusMessageIter *iter) : iter_(iter)
    {
    }

    Writer &str(const std::string &value);
    Writer &objectPath(const std::string &value);
    Writer &i32(std::int32_t value);
    Writer &u32(std::uint32_t value);
    Writer &boolean(bool value);
    Writer &bytes(const std::vector<std::uint8_t> &value);
    Writer &strings(const std::vector<std::string> &value);

    /// A container: @p kind is DBUS_TYPE_ARRAY, _VARIANT, _STRUCT or
    /// _DICT_ENTRY; @p signature the contained type (arrays, variants).
    Writer &open(int32_t kind, const char *signature, const std::function<void(Writer &)> &body);
    Writer &variant(const char *signature, const std::function<void(Writer &)> &body)
    {
        return open(DBUS_TYPE_VARIANT, signature, body);
    }
    Writer &array(const char *signature, const std::function<void(Writer &)> &body)
    {
        return open(DBUS_TYPE_ARRAY, signature, body);
    }
    Writer &structure(const std::function<void(Writer &)> &body)
    {
        return open(DBUS_TYPE_STRUCT, nullptr, body);
    }
    /// One {key: variant} entry of an a{sv}.
    Writer &entry(const std::string &key, const char *signature, const std::function<void(Writer &)> &value);

  private:
    DBusMessageIter own_{};
    DBusMessageIter *iter_ = nullptr;
};

/// Reads a message's arguments in order.
class Reader
{
  public:
    explicit Reader(DBusMessage *message);
    explicit Reader(DBusMessageIter iter) : iter_(iter), valid_(true)
    {
    }

    int32_t type() const;
    bool atEnd() const
    {
        return type() == DBUS_TYPE_INVALID;
    }
    std::string str();
    std::int32_t i32();
    std::uint32_t u32();
    std::uint64_t u64();
    bool boolean();
    /// A unix file descriptor passed with the message (type 'h'): a
    /// descriptor of the caller's own, to close; -1 when there is none.
    int32_t unixFd();
    /// The container at the cursor, and the cursor moved past it.
    Reader recurse();
    /// Past the value at the cursor, whatever it is.
    void skip();

  private:
    DBusMessageIter iter_{};
    bool valid_ = false;
};

class Connection
{
  public:
    /// The session bus, opened on first use; nullptr when there is none.
    static Connection *session();
    /// The system bus (logind), likewise.
    static Connection *system();
    /// A private connection to @p address (tests, a second client).
    static std::unique_ptr<Connection> open(DBusBusType bus);

    ~Connection();
    Connection(const Connection &) = delete;
    Connection &operator=(const Connection &) = delete;

    DBusConnection *raw() const
    {
        return connection_;
    }
    std::string uniqueName() const;

    /// Own @p name; false when another connection has it.
    bool requestName(const std::string &name);
    void releaseName(const std::string &name);
    /// Whether anyone owns @p name.
    bool nameHasOwner(const std::string &name, int32_t timeoutMs = 500);

    /// Call and wait up to @p timeoutMs; the reply, or nothing with the
    /// reason in lastError() - a D-Bus error included.
    Message call(const Message &request, int32_t timeoutMs);
    /// Send without waiting (signals, replies, calls whose answer we skip).
    void send(const Message &message);

    /// Answer calls to @p path with @p handler: it returns true when it
    /// handled (and replied to) the call.
    using Handler = std::function<bool(DBusMessage *)>;
    bool exportObject(const std::string &path, Handler handler);
    void unexportObject(const std::string &path);

    /// Watch signals matching @p rule ("type='signal',interface='...'").
    void addMatch(const std::string &rule, Handler handler);

    /// Read, write and dispatch what is waiting, never blocking.
    void dispatch();

    std::string lastError() const
    {
        return error_;
    }

  private:
    explicit Connection(DBusConnection *connection, bool shared);
    static DBusHandlerResult onMessage(DBusConnection *, DBusMessage *message, void *self);
    static DBusHandlerResult onFilter(DBusConnection *, DBusMessage *message, void *self);

    DBusConnection *connection_ = nullptr;
    bool shared_ = true;
    std::map<std::string, Handler> objects_;
    std::vector<Handler> signalHandlers_;
    bool filterInstalled_ = false;
    std::string error_;
};

/// Properties.Get(@p interface, @p property) on (@p destination, @p path),
/// read as an unsigned or signed integer; -1 when it is not there.
int64_t propertyInt(Connection &bus, const char *destination, const char *path, const char *interface,
                    const char *property, int32_t timeoutMs = 500);

} // namespace Kaiwa::Platform::DBus
