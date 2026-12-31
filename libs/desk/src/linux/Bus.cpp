#include "Bus.h"

#include "Append.h"
#include "BusArg.h"
#include "BusError.h"
#include "BusMessage.h"

#include <poll.h>
#include <unistd.h>
#include <chrono>

namespace updraft::desk
{

std::unique_ptr<Bus> Bus::open(const std::string& address, std::string* err)
{
    dbus_threads_init_default();

    BusError error;
    DBusConnection* connection = address.empty() ? dbus_bus_get_private(DBUS_BUS_SESSION, &error.e)
                                                 : dbus_connection_open_private(address.c_str(), &error.e);

    if (connection && !address.empty() && !dbus_bus_register(connection, &error.e))
    {
        dbus_connection_close(connection);
        dbus_connection_unref(connection);
        connection = nullptr;
    }

    if (!connection)
    {
        *err = error.text();

        return nullptr;
    }

    dbus_connection_set_exit_on_disconnect(connection, false);
    return std::unique_ptr<Bus>(new Bus(connection));
}

Bus::Bus(DBusConnection* c)
    : m_c(c),
      m_name(dbus_bus_get_unique_name(c))
{
    const auto work = [this]
    {
        run();
    };

    m_thread.start(work);
}

Bus::~Bus()
{
    m_thread.stop();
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

    while (!m_thread.stopping() && !m_lost)
    {
        pollfd otherPoll{ fd, POLLIN, 0 };

        ::poll(&otherPoll, 1, 50);

        if (!dbus_connection_read_write(m_c, 0))
        {
            m_lost = true;
        }

        while (DBusMessage* message = dbus_connection_pop_message(m_c))
        {
            take(message);
            dbus_message_unref(message);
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

        const char* path = dbus_message_get_path(m);
        const char* member = dbus_message_get_member(m);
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

    Reply reply;
    reply.message = BusMessage::read(m);
    reply.ok = type == DBUS_MESSAGE_TYPE_METHOD_RETURN;

    if (!reply.ok)
    {
        reply.error =
            std::string(dbus_message_get_error_name(m)) + ": " + reply.message.args[std::size_t(0)].asString();
    }

    {
        const std::lock_guard lock(m_lock);

        const std::uint32_t serial = dbus_message_get_reply_serial(m);
        if (m_waiting.contains(serial))
        {
            m_replies[serial] = std::move(reply);
        }
    }

    m_arrived.notify_all();
}

DBusMessage* Bus::message(const std::string& to, const std::string& path, const std::string& interface,
                          const std::string& method, const BusArgs& args)
{
    DBusMessage* message = dbus_message_new_method_call(to.c_str(), path.c_str(), interface.c_str(), method.c_str());

    if (!message)
    {
        return nullptr;
    }

    DBusMessageIter it;

    dbus_message_iter_init_append(message, &it);

    for (const BusArg::Value& a : args)
    {
        std::visit(Append
        {
            &it
        }, a);
    }

    return message;
}

Bus::Reply Bus::call(const std::string& to, const std::string& path, const std::string& interface,
                     const std::string& method, const BusArgs& args, int timeoutMs)
{
    Reply out;
    DBusMessage* dBusMessage = message(to, path, interface, method, args);
    std::unique_lock lock(m_lock);
    std::uint32_t serial = 0;

    if (!dBusMessage || m_lost || !dbus_connection_send(m_c, dBusMessage, &serial))
    {
        if (dBusMessage)
        {
            dbus_message_unref(dBusMessage);
        }

        out.error = "the D-Bus connection is gone";
        return out;
    }

    m_waiting[serial] = true; // with the lock held since before it went out, so its answer cannot be missed
    dbus_message_unref(dBusMessage);
    lock.unlock();
    dbus_connection_flush(m_c);
    lock.lock();

    const auto hasReply = [&]
    {
        return m_replies.contains(serial) || m_lost;
    };

    const bool answered = m_arrived.wait_for(lock, std::chrono::milliseconds(timeoutMs), hasReply);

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
    DBusMessage* dBusMessage = message(to, path, interface, method, args);

    if (!dBusMessage)
    {
        return false;
    }

    dbus_message_set_no_reply(dBusMessage, true);

    const bool ok = !m_lost && dbus_connection_send(m_c, dBusMessage, nullptr);

    dbus_message_unref(dBusMessage);

    if (ok)
    {
        dbus_connection_flush(m_c);
    }

    return ok;
}

} // namespace updraft::desk
