#include "Bus.h"

#include <poll.h>
#include <unistd.h>

#include <chrono>

namespace updraft::desk
{

using base::Json;

void Fd::reset()
{
    if (m_fd >= 0)
    {
        ::close(m_fd);
    }

    m_fd = -1;
}

namespace
{

Json valueAt(DBusMessageIter* it, std::vector<Fd>* fds);

template <class T>
T basic(DBusMessageIter* it)
{
    T v{};
    dbus_message_iter_get_basic(it, &v);
    return v;
}

// An array: a dictionary with text keys becomes an object, anything else a list.
Json arrayAt(DBusMessageIter* it, std::vector<Fd>* fds)
{
    const bool dict = dbus_message_iter_get_element_type(it) == DBUS_TYPE_DICT_ENTRY;
    Json out = dict ? Json(Json::Object{}) : Json(Json::Array{});

    DBusMessageIter e;
    for (dbus_message_iter_recurse(it, &e); dbus_message_iter_get_arg_type(&e) != DBUS_TYPE_INVALID;
         dbus_message_iter_next(&e))
    {
        if (!dict)
        {
            out.push(valueAt(&e, fds));
            continue;
        }

        DBusMessageIter pair;
        dbus_message_iter_recurse(&e, &pair);
        const Json key = valueAt(&pair, fds);
        dbus_message_iter_next(&pair);

        if (key.isString())
        {
            out.set(key.asString(), valueAt(&pair, fds));
        }
    }

    return out;
}

Json valueAt(DBusMessageIter* it, std::vector<Fd>* fds)
{
    switch (dbus_message_iter_get_arg_type(it))
    {
    case DBUS_TYPE_BOOLEAN:
        return basic<dbus_bool_t>(it) != 0;
    case DBUS_TYPE_BYTE:
        return int(basic<unsigned char>(it));
    case DBUS_TYPE_INT16:
        return int(basic<dbus_int16_t>(it));
    case DBUS_TYPE_UINT16:
        return int(basic<dbus_uint16_t>(it));
    case DBUS_TYPE_INT32:
        return int(basic<dbus_int32_t>(it));
    case DBUS_TYPE_UINT32:
        return double(basic<dbus_uint32_t>(it));
    case DBUS_TYPE_INT64:
        return double(basic<dbus_int64_t>(it));
    case DBUS_TYPE_UINT64:
        return double(basic<dbus_uint64_t>(it));
    case DBUS_TYPE_DOUBLE:
        return basic<double>(it);
    case DBUS_TYPE_STRING:
    case DBUS_TYPE_OBJECT_PATH:
    case DBUS_TYPE_SIGNATURE:
        return std::string(basic<const char*>(it));
    case DBUS_TYPE_UNIX_FD:
        fds->emplace_back(basic<int>(it));
        return int(fds->size()) - 1;
    case DBUS_TYPE_ARRAY:
        return arrayAt(it, fds);
    case DBUS_TYPE_VARIANT:
    {
        DBusMessageIter inner;
        dbus_message_iter_recurse(it, &inner);
        return valueAt(&inner, fds);
    }
    case DBUS_TYPE_STRUCT:
    {
        Json out = Json::Array{};

        DBusMessageIter e;
        for (dbus_message_iter_recurse(it, &e); dbus_message_iter_get_arg_type(&e) != DBUS_TYPE_INVALID;
             dbus_message_iter_next(&e))
        {
            out.push(valueAt(&e, fds));
        }

        return out;
    }
    default:
        return {};
    }
}

struct Append
{
    DBusMessageIter* it;

    void text(int type, const std::string& s) const
    {
        const char* p = s.c_str();
        dbus_message_iter_append_basic(it, type, &p);
    }

    void operator()(const std::string& s) const { text(DBUS_TYPE_STRING, s); }

    void operator()(const BusArg::Path& p) const { text(DBUS_TYPE_OBJECT_PATH, p.value); }

    void operator()(std::int32_t v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_INT32, &v); }

    void operator()(std::uint32_t v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_UINT32, &v); }

    void operator()(double v) const { dbus_message_iter_append_basic(it, DBUS_TYPE_DOUBLE, &v); }

    void operator()(bool v) const
    {
        const dbus_bool_t b = v;
        dbus_message_iter_append_basic(it, DBUS_TYPE_BOOLEAN, &b);
    }

    void operator()(const BusArg::Options& o) const
    {
        DBusMessageIter dict;
        dbus_message_iter_open_container(it, DBUS_TYPE_ARRAY, "{sv}", &dict);

        for (const auto& [key, value] : o)
        {
            DBusMessageIter entry, variant;
            dbus_message_iter_open_container(&dict, DBUS_TYPE_DICT_ENTRY, nullptr, &entry);
            Append{ &entry }(key);
            static constexpr const char* kTypes[] = { "b", "i", "u", "s" };
            dbus_message_iter_open_container(&entry, DBUS_TYPE_VARIANT, kTypes[value.index()], &variant);
            std::visit(Append
            {
                &variant
            }, value);
            dbus_message_iter_close_container(&entry, &variant);
            dbus_message_iter_close_container(&dict, &entry);
        }

        dbus_message_iter_close_container(it, &dict);
    }
};

struct BusError
{
    DBusError e;

    BusError() { dbus_error_init(&e); }

    ~BusError() { dbus_error_free(&e); }

    std::string text() const { return e.message ? e.message : "D-Bus error"; }
};

} // namespace

BusMessage BusMessage::read(DBusMessage* m)
{
    BusMessage out;
    DBusMessageIter it;

    if (!dbus_message_iter_init(m, &it))
    {
        return out;
    }

    do
    {
        out.args.push(valueAt(&it, &out.fds));
    } while (dbus_message_iter_next(&it));

    return out;
}

std::unique_ptr<Bus> Bus::open(const std::string& address, std::string* err)
{
    dbus_threads_init_default();
    BusError e;
    DBusConnection* c = address.empty() ? dbus_bus_get_private(DBUS_BUS_SESSION, &e.e)
                                        : dbus_connection_open_private(address.c_str(), &e.e);

    if (c && !address.empty() && !dbus_bus_register(c, &e.e))
    {
        dbus_connection_close(c);
        dbus_connection_unref(c);
        c = nullptr;
    }

    if (!c)
    {
        *err = e.text();
        return nullptr;
    }

    dbus_connection_set_exit_on_disconnect(c, false);
    return std::unique_ptr<Bus>(new Bus(c));
}

Bus::Bus(DBusConnection* c)
    : m_c(c),
      m_name(dbus_bus_get_unique_name(c)),
      m_thread(
          [this]
          {
              run();
          })
{}

Bus::~Bus()
{
    m_on = false;
    m_thread.join();
    dbus_connection_close(m_c);
    dbus_connection_unref(m_c);
}

void Bus::listen(const std::string& rule, SignalFn f)
{
    {
        const std::lock_guard lock(m_lock);
        m_onSignal = std::move(f);
    }

    call("org.freedesktop.DBus", "/org/freedesktop/DBus", "org.freedesktop.DBus", "AddMatch", { rule });
}

void Bus::run()
{
    int fd = -1;
    dbus_connection_get_unix_fd(m_c, &fd);

    while (m_on && !m_lost)
    {
        pollfd p{ fd, POLLIN, 0 };
        ::poll(&p, 1, 50);

        if (!dbus_connection_read_write(m_c, 0))
        {
            m_lost = true;
        }

        while (DBusMessage* m = dbus_connection_pop_message(m_c))
        {
            take(m);
            dbus_message_unref(m);
        }
    }

    m_arrived.notify_all();
}

void Bus::take(DBusMessage* m)
{
    const int type = dbus_message_get_type(m);

    if (type == DBUS_MESSAGE_TYPE_SIGNAL)
    {
        SignalFn f;

        {
            const std::lock_guard lock(m_lock);
            f = m_onSignal;
        }

        const char *path = dbus_message_get_path(m), *member = dbus_message_get_member(m);
        if (f)
        {
            f(path ? path : "", member ? member : "", BusMessage::read(m).args);
        }

        return;
    }

    if (type != DBUS_MESSAGE_TYPE_METHOD_RETURN && type != DBUS_MESSAGE_TYPE_ERROR)
    {
        return;
    }

    Reply r;
    r.message = BusMessage::read(m);
    r.ok = type == DBUS_MESSAGE_TYPE_METHOD_RETURN;

    if (!r.ok)
    {
        r.error = std::string(dbus_message_get_error_name(m)) + ": " + r.message.args[std::size_t(0)].asString();
    }

    {
        const std::lock_guard lock(m_lock);

        const std::uint32_t serial = dbus_message_get_reply_serial(m);
        if (m_waiting.contains(serial))
        {
            m_replies[serial] = std::move(r);
        }
    }

    m_arrived.notify_all();
}

DBusMessage* Bus::message(const std::string& to, const std::string& path, const std::string& interface,
                          const std::string& method, const BusArgs& args)
{
    DBusMessage* m = dbus_message_new_method_call(to.c_str(), path.c_str(), interface.c_str(), method.c_str());

    if (!m)
    {
        return nullptr;
    }

    DBusMessageIter it;
    dbus_message_iter_init_append(m, &it);

    for (const BusArg::Value& a : args)
    {
        std::visit(Append
        {
            &it
        }, a);
    }

    return m;
}

Bus::Reply Bus::call(const std::string& to, const std::string& path, const std::string& interface,
                     const std::string& method, const BusArgs& args, int timeoutMs)
{
    Reply out;
    DBusMessage* m = message(to, path, interface, method, args);
    std::unique_lock lock(m_lock);
    std::uint32_t serial = 0;

    if (!m || m_lost || !dbus_connection_send(m_c, m, &serial))
    {
        if (m)
        {
            dbus_message_unref(m);
        }

        out.error = "the D-Bus connection is gone";
        return out;
    }

    m_waiting[serial] = true; // with the lock held since before it went out, so its answer cannot be missed
    dbus_message_unref(m);
    lock.unlock();
    dbus_connection_flush(m_c);
    lock.lock();
    const bool answered = m_arrived.wait_for(lock, std::chrono::milliseconds(timeoutMs),
                                             [&]
                                             {
                                                 return m_replies.contains(serial) || m_lost;
                                             });
    m_waiting.erase(serial);

    if (answered && m_replies.contains(serial))
    {
        out = std::move(m_replies[serial]);
        m_replies.erase(serial);
        return out;
    }

    out.error = answered ? "the D-Bus connection is gone" : "no answer to " + method;
    return out;
}

bool Bus::send(const std::string& to, const std::string& path, const std::string& interface, const std::string& method,
               const BusArgs& args)
{
    DBusMessage* m = message(to, path, interface, method, args);

    if (!m)
    {
        return false;
    }

    dbus_message_set_no_reply(m, true);
    const bool ok = !m_lost && dbus_connection_send(m_c, m, nullptr);
    dbus_message_unref(m);

    if (ok)
    {
        dbus_connection_flush(m_c);
    }

    return ok;
}

} // namespace updraft::desk
