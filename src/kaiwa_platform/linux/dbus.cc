/// @file dbus.cc
/// @brief The libdbus-1 wrapper (spec 026 T057, research R7). See the header.

#include "dbus.hh"

#include <cstdint>
#include <mutex>

namespace Kaiwa::Platform::DBus
{

namespace
{
void initThreads()
{
    static std::once_flag once;
    // Connections are used from the main thread and, in tests, from a
    // second one; libdbus needs to be told before the first connection.
    std::call_once(once, [] { dbus_threads_init_default(); });
}
} // namespace

// ── Message ──────────────────────────────────────────────────────────

Message Message::methodCall(const char *destination, const char *path, const char *interface, const char *method)
{
    return Message(dbus_message_new_method_call(destination, path, interface, method));
}

Message Message::signal(const char *path, const char *interface, const char *name)
{
    return Message(dbus_message_new_signal(path, interface, name));
}

Message Message::methodReturn(DBusMessage *call)
{
    return Message(dbus_message_new_method_return(call));
}

Message Message::error(DBusMessage *call, const char *name, const std::string &text)
{
    return Message(dbus_message_new_error(call, name, text.c_str()));
}

// ── Writer ───────────────────────────────────────────────────────────

Writer::Writer(DBusMessage *message) : iter_(&own_)
{
    dbus_message_iter_init_append(message, &own_);
}

Writer &Writer::str(const std::string &value)
{
    const char *text = value.c_str();
    dbus_message_iter_append_basic(iter_, DBUS_TYPE_STRING, static_cast<const void *>(&text));
    return *this;
}

Writer &Writer::objectPath(const std::string &value)
{
    const char *text = value.c_str();
    dbus_message_iter_append_basic(iter_, DBUS_TYPE_OBJECT_PATH, static_cast<const void *>(&text));
    return *this;
}

Writer &Writer::i32(std::int32_t value)
{
    dbus_int32_t v = value;
    dbus_message_iter_append_basic(iter_, DBUS_TYPE_INT32, &v);
    return *this;
}

Writer &Writer::u32(std::uint32_t value)
{
    dbus_uint32_t v = value;
    dbus_message_iter_append_basic(iter_, DBUS_TYPE_UINT32, &v);
    return *this;
}

Writer &Writer::boolean(bool value)
{
    dbus_bool_t v = value ? TRUE : FALSE;
    dbus_message_iter_append_basic(iter_, DBUS_TYPE_BOOLEAN, &v);
    return *this;
}

Writer &Writer::bytes(const std::vector<std::uint8_t> &value)
{
    return array(DBUS_TYPE_BYTE_AS_STRING,
                 [&](Writer &w)
                 {
                     const std::uint8_t *data = value.data();
                     dbus_message_iter_append_fixed_array(w.iter_, DBUS_TYPE_BYTE, static_cast<const void *>(&data),
                                                          static_cast<int32_t>(value.size()));
                 });
}

Writer &Writer::strings(const std::vector<std::string> &value)
{
    return array(DBUS_TYPE_STRING_AS_STRING,
                 [&](Writer &w)
                 {
                     for (const auto &s : value)
                     {
                         w.str(s);
                     }
                 });
}

Writer &Writer::open(int32_t kind, const char *signature, const std::function<void(Writer &)> &body)
{
    DBusMessageIter inner{};
    dbus_message_iter_open_container(iter_, kind, signature, &inner);
    Writer child(&inner);
    body(child);
    dbus_message_iter_close_container(iter_, &inner);
    return *this;
}

Writer &Writer::entry(const std::string &key, const char *signature, const std::function<void(Writer &)> &value)
{
    return open(DBUS_TYPE_DICT_ENTRY, nullptr,
                [&](Writer &e)
                {
                    e.str(key);
                    e.variant(signature, value);
                });
}

// ── Reader ───────────────────────────────────────────────────────────

Reader::Reader(DBusMessage *message)
{
    valid_ = dbus_message_iter_init(message, &iter_) != FALSE;
}

int32_t Reader::type() const
{
    return valid_ ? dbus_message_iter_get_arg_type(const_cast<DBusMessageIter *>(&iter_)) : DBUS_TYPE_INVALID;
}

std::string Reader::str()
{
    std::string out;
    if (type() == DBUS_TYPE_STRING || type() == DBUS_TYPE_OBJECT_PATH)
    {
        const char *text = nullptr;
        dbus_message_iter_get_basic(&iter_, static_cast<void *>(&text));
        out = text != nullptr ? text : "";
    }
    skip();
    return out;
}

std::int32_t Reader::i32()
{
    dbus_int32_t v = 0;
    if (type() == DBUS_TYPE_INT32)
    {
        dbus_message_iter_get_basic(&iter_, &v);
    }
    skip();
    return v;
}

std::uint32_t Reader::u32()
{
    dbus_uint32_t v = 0;
    if (type() == DBUS_TYPE_UINT32)
    {
        dbus_message_iter_get_basic(&iter_, &v);
    }
    skip();
    return v;
}

std::uint64_t Reader::u64()
{
    dbus_uint64_t v = 0;
    if (type() == DBUS_TYPE_UINT64)
    {
        dbus_message_iter_get_basic(&iter_, &v);
    }
    skip();
    return v;
}

int32_t Reader::unixFd()
{
    int32_t fd = -1;
    if (type() == DBUS_TYPE_UNIX_FD)
    {
        // libdbus hands out a duplicate; it is ours from here.
        dbus_message_iter_get_basic(&iter_, &fd);
    }
    skip();
    return fd;
}

bool Reader::boolean()
{
    dbus_bool_t v = FALSE;
    if (type() == DBUS_TYPE_BOOLEAN)
    {
        dbus_message_iter_get_basic(&iter_, &v);
    }
    skip();
    return v != FALSE;
}

Reader Reader::recurse()
{
    DBusMessageIter inner{};
    Reader child(inner);
    child.valid_ = false;
    if (type() == DBUS_TYPE_ARRAY || type() == DBUS_TYPE_VARIANT || type() == DBUS_TYPE_STRUCT ||
        type() == DBUS_TYPE_DICT_ENTRY)
    {
        dbus_message_iter_recurse(&iter_, &child.iter_);
        child.valid_ = true;
    }
    skip();
    return child;
}

void Reader::skip()
{
    if (valid_ && !dbus_message_iter_next(&iter_))
    {
        valid_ = false;
    }
}

// ── Connection ───────────────────────────────────────────────────────

Connection::Connection(DBusConnection *connection, bool shared) : connection_(connection), shared_(shared)
{
    // A lost bus must not end the process, which is libdbus's default.
    dbus_connection_set_exit_on_disconnect(connection_, FALSE);
}

Connection::~Connection()
{
    if (connection_ != nullptr)
    {
        if (!shared_)
        {
            dbus_connection_close(connection_);
        }
        dbus_connection_unref(connection_);
    }
}

Connection *Connection::session()
{
    // The static owns it and frees it at exit; the analyzer loses track of a
    // static local's initialiser and calls that a leak.
    // NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks)
    static std::unique_ptr<Connection> bus = []
    {
        initThreads();
        DBusError error;
        dbus_error_init(&error);
        DBusConnection *raw = dbus_bus_get(DBUS_BUS_SESSION, &error);
        dbus_error_free(&error);
        return raw != nullptr ? std::unique_ptr<Connection>(new Connection(raw, true)) : nullptr;
    }();
    return bus.get();
}

Connection *Connection::system()
{
    // As session(): the static owns it.
    // NOLINTNEXTLINE(clang-analyzer-cplusplus.NewDeleteLeaks)
    static std::unique_ptr<Connection> bus = []
    {
        initThreads();
        DBusError error;
        dbus_error_init(&error);
        DBusConnection *raw = dbus_bus_get(DBUS_BUS_SYSTEM, &error);
        dbus_error_free(&error);
        return raw != nullptr ? std::unique_ptr<Connection>(new Connection(raw, true)) : nullptr;
    }();
    return bus.get();
}

std::unique_ptr<Connection> Connection::open(DBusBusType bus)
{
    initThreads();
    DBusError error;
    dbus_error_init(&error);
    DBusConnection *raw = dbus_bus_get_private(bus, &error);
    dbus_error_free(&error);
    return raw != nullptr ? std::unique_ptr<Connection>(new Connection(raw, false)) : nullptr;
}

std::string Connection::uniqueName() const
{
    const char *name = dbus_bus_get_unique_name(connection_);
    return name != nullptr ? name : "";
}

bool Connection::requestName(const std::string &name)
{
    DBusError error;
    dbus_error_init(&error);
    const int32_t result = dbus_bus_request_name(connection_, name.c_str(), DBUS_NAME_FLAG_DO_NOT_QUEUE, &error);
    if (dbus_error_is_set(&error))
    {
        error_ = error.message;
        dbus_error_free(&error);
        return false;
    }
    return result == DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER || result == DBUS_REQUEST_NAME_REPLY_ALREADY_OWNER;
}

void Connection::releaseName(const std::string &name)
{
    DBusError error;
    dbus_error_init(&error);
    dbus_bus_release_name(connection_, name.c_str(), &error);
    dbus_error_free(&error);
}

bool Connection::nameHasOwner(const std::string &name, int32_t timeoutMs)
{
    Message request =
        Message::methodCall("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "NameHasOwner");
    Writer(request.get()).str(name);
    const Message reply = call(request, timeoutMs);
    return reply && Reader(reply.get()).boolean();
}

Message Connection::call(const Message &request, int32_t timeoutMs)
{
    DBusError error;
    dbus_error_init(&error);
    DBusMessage *reply = dbus_connection_send_with_reply_and_block(connection_, request.get(), timeoutMs, &error);
    if (dbus_error_is_set(&error))
    {
        error_ = std::string(error.name) + ": " + error.message;
        dbus_error_free(&error);
        return Message();
    }
    return Message(reply);
}

void Connection::send(const Message &message)
{
    dbus_connection_send(connection_, message.get(), nullptr);
    dbus_connection_flush(connection_);
}

DBusHandlerResult Connection::onMessage(DBusConnection *, DBusMessage *message, void *self)
{
    auto *connection = static_cast<Connection *>(self);
    const char *path = dbus_message_get_path(message);
    const auto found = path != nullptr ? connection->objects_.find(path) : connection->objects_.end();
    if (found != connection->objects_.end() && found->second(message))
    {
        return DBUS_HANDLER_RESULT_HANDLED;
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

DBusHandlerResult Connection::onFilter(DBusConnection *, DBusMessage *message, void *self)
{
    auto *connection = static_cast<Connection *>(self);
    if (dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_SIGNAL)
    {
        for (const auto &handler : connection->signalHandlers_)
        {
            handler(message);
        }
    }
    return DBUS_HANDLER_RESULT_NOT_YET_HANDLED;
}

bool Connection::exportObject(const std::string &path, Handler handler)
{
    objects_[path] = std::move(handler);
    static const DBusObjectPathVTable vtable = {nullptr, &Connection::onMessage, nullptr, nullptr, nullptr, nullptr};
    DBusError error;
    dbus_error_init(&error);
    const bool ok = dbus_connection_try_register_object_path(connection_, path.c_str(), &vtable, this, &error);
    if (dbus_error_is_set(&error))
    {
        error_ = error.message;
        dbus_error_free(&error);
    }
    return ok;
}

void Connection::unexportObject(const std::string &path)
{
    dbus_connection_unregister_object_path(connection_, path.c_str());
    objects_.erase(path);
}

void Connection::addMatch(const std::string &rule, Handler handler)
{
    if (!filterInstalled_)
    {
        dbus_connection_add_filter(connection_, &Connection::onFilter, this, nullptr);
        filterInstalled_ = true;
    }
    signalHandlers_.push_back(std::move(handler));
    dbus_bus_add_match(connection_, rule.c_str(), nullptr);
}

void Connection::dispatch()
{
    dbus_connection_read_write(connection_, 0);
    while (dbus_connection_dispatch(connection_) == DBUS_DISPATCH_DATA_REMAINS)
    {
    }
}

int64_t propertyInt(Connection &bus, const char *destination, const char *path, const char *interface,
                    const char *property, int32_t timeoutMs)
{
    Message request = Message::methodCall(destination, path, "org.freedesktop.DBus.Properties", "Get");
    Writer(request.get()).str(interface).str(property);
    const Message reply = bus.call(request, timeoutMs);
    if (!reply)
    {
        return -1;
    }
    Reader args(reply.get());
    Reader value = args.recurse(); // the variant
    if (value.type() == DBUS_TYPE_UINT32)
    {
        return static_cast<int64_t>(value.u32());
    }
    if (value.type() == DBUS_TYPE_INT32)
    {
        return value.i32();
    }
    return -1;
}

} // namespace Kaiwa::Platform::DBus
