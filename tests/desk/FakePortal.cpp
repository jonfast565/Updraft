#include "FakePortal.h"

#include "support/Wait.h"
#ifdef UPDRAFT_TEST_DBUS
#include "../../libs/desk/src/linux/BusMessage.h"
#endif

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <thread>

using namespace updraft;
#ifdef UPDRAFT_TEST_DBUS
using namespace updraft::desk;

bool FakePortal::start(const std::string& address)
{
    dbus_threads_init_default();

    DBusError error;

    dbus_error_init(&error);

    // the bus's socket is there a moment before it answers
    const auto done = [&]
    {
        dbus_error_free(&error);
        m_c = dbus_connection_open_private(address.c_str(), &error);
        return m_c != nullptr;
    };

    test::Wait::until(done);

    if (!m_c || !dbus_bus_register(m_c, &error))
    {
        return false;
    }

    dbus_connection_set_exit_on_disconnect(m_c, false);

    if (dbus_bus_request_name(m_c, "org.freedesktop.portal.Desktop", 0, &error) !=
        DBUS_REQUEST_NAME_REPLY_PRIMARY_OWNER)
    {
        return false;
    }

    const auto work = [this]
    {
        run();
    };

    m_thread = std::thread(work);
    return true;
}

void FakePortal::crash()
{
    m_on = false;

    if (m_thread.joinable())
    {
        m_thread.join();
    }

    if (m_c)
    {
        dbus_connection_close(m_c);
        dbus_connection_unref(m_c);
    }

    m_c = nullptr;
}

std::optional<FakePortal::Call> FakePortal::last(const std::string& method)
{
    const auto all = calls();
    for (auto c = all.rbegin(); c != all.rend(); ++c)
    {
        if (c->method == method)
        {
            return *c;
        }
    }

    return std::nullopt;
}

void FakePortal::run()
{
    while (m_on && dbus_connection_read_write(m_c, 20))
    {
        while (DBusMessage* message = dbus_connection_pop_message(m_c))
        {
            if (dbus_message_get_type(message) == DBUS_MESSAGE_TYPE_METHOD_CALL)
            {
                handle(message);
            }

            dbus_message_unref(message);
        }
    }
}

void FakePortal::entry(DBusMessageIter* dict, const char* key, const char* type,
                       const std::function<void(DBusMessageIter*)>& fill)
{
    DBusMessageIter iter;
    DBusMessageIter dBusMessageIter;

    dbus_message_iter_open_container(dict, DBUS_TYPE_DICT_ENTRY, nullptr, &iter);
    dbus_message_iter_append_basic(&iter, DBUS_TYPE_STRING, &key);
    dbus_message_iter_open_container(&iter, DBUS_TYPE_VARIANT, type, &dBusMessageIter);
    fill(&dBusMessageIter);
    dbus_message_iter_close_container(&iter, &dBusMessageIter);
    dbus_message_iter_close_container(dict, &iter);
}

void FakePortal::handle(DBusMessage* m)
{
    const std::string method = dbus_message_get_member(m);
    const std::string path = dbus_message_get_path(m);
    const base::Json args = BusMessage::read(m).args;

    {
        const std::lock_guard guard(m_lock);

        m_calls.push_back({ method, path, args });
    }

    DBusMessage* answer = dbus_message_new_method_return(m);
    DBusMessageIter it;

    dbus_message_iter_init_append(answer, &it);

    if (method == "Get")
    {
        const std::string iface = args[std::size_t(0)].asString();
        const auto found = properties.find(iface.substr(iface.rfind('.') + 1) + "." + args[std::size_t(1)].asString());
        if (found == properties.end())
        {
            dbus_message_unref(answer);
            answer = dbus_message_new_error(m, "org.freedesktop.DBus.Error.InvalidArgs", "no such interface");
        }
        else
        {
            variantU(&it, found->second);
        }
    }
    else if (method == "OpenPipeWireRemote" || method == "ConnectToEIS")
    {
        int fds[2];

        REQUIRE(::pipe(fds) == 0);
        dbus_message_iter_append_basic(&it, DBUS_TYPE_UNIX_FD, &fds[0]);
        ::close(fds[0]);
        ::close(fds[1]);
    }
    else if (const std::string token = args[args.size() ? args.size() - 1 : 0]["handle_token"].asString();
             !token.empty())
    {
        return request(m, answer, &it, method, args, token);
    }

    if (!dbus_message_get_no_reply(m))
    {
        dbus_connection_send(m_c, answer, nullptr);
    }

    dbus_message_unref(answer);
    dbus_connection_flush(m_c);
}

void FakePortal::request(DBusMessage* m, DBusMessage* answer, DBusMessageIter* it, const std::string& method,
                         const base::Json& args, const std::string& token)
{
    std::string sender = std::string(dbus_message_get_sender(m)).substr(1);

    std::ranges::replace(sender, '.', '_');

    const std::string path = "/org/freedesktop/portal/desktop/request/" + sender + "/" + token;
    const char* p = path.c_str();

    dbus_message_iter_append_basic(it, DBUS_TYPE_OBJECT_PATH, &p);
    dbus_connection_send(m_c, answer, nullptr);
    dbus_message_unref(answer);

    const base::Json& options = args[args.size() - 1];
    std::uint32_t code = responses.contains(method) ? responses[method] : 0;

    if (refuseTokens && options.contains("restore_token"))
    {
        code = 2;
    }

    if (code != 99)
    {
        respond(path, method, code, options["session_handle_token"].asString());
    }

    dbus_connection_flush(m_c);
}

void FakePortal::respond(const std::string& path, const std::string& method, std::uint32_t code,
                         const std::string& sessionToken)
{
    DBusMessage* message = dbus_message_new_signal(path.c_str(), "org.freedesktop.portal.Request", "Response");
    DBusMessageIter it;
    DBusMessageIter dict;

    dbus_message_iter_init_append(message, &it);
    dbus_message_iter_append_basic(&it, DBUS_TYPE_UINT32, &code);
    dbus_message_iter_open_container(&it, DBUS_TYPE_ARRAY, "{sv}", &dict);

    if (method == "CreateSession")
    {
        m_session = "/org/freedesktop/portal/desktop/session/" + sessionToken;

        const auto fill = [&](DBusMessageIter* v)
        {
            text(v, m_session);
        };

        entry(&dict, "session_handle", "s", fill);
    }

    if (method == "Start" && code == 0)
    {
        const auto fill = [&](DBusMessageIter* v)
        {
            dbus_message_iter_append_basic(v, DBUS_TYPE_UINT32, &devices);
        };

        entry(&dict, "devices", "u", fill);

        const auto addToken = [&](DBusMessageIter* v)
        {
            text(v, "next-token");
        };

        entry(&dict, "restore_token", "s", addToken);

        const auto addStreams = [&](DBusMessageIter* v)
        {
            DBusMessageIter list;
            DBusMessageIter one;
            DBusMessageIter props;

            dbus_message_iter_open_container(v, DBUS_TYPE_ARRAY, "(ua{sv})", &list);
            dbus_message_iter_open_container(&list, DBUS_TYPE_STRUCT, nullptr, &one);

            const std::uint32_t node = 42;

            dbus_message_iter_append_basic(&one, DBUS_TYPE_UINT32, &node);
            dbus_message_iter_open_container(&one, DBUS_TYPE_ARRAY, "{sv}", &props);

            const auto addPosition = [](DBusMessageIter* x)
            {
                pair(x, 1920, 0);
            };

            entry(&props, "position", "(ii)", addPosition);

            const auto addSize = [](DBusMessageIter* x)
            {
                pair(x, 1280, 800);
            };

            entry(&props, "size", "(ii)", addSize);

            const auto addMapping = [](DBusMessageIter* x)
            {
                text(x, "screen-2");
            };

            entry(&props, "mapping_id", "s", addMapping);
            dbus_message_iter_close_container(&one, &props);
            dbus_message_iter_close_container(&list, &one);
            dbus_message_iter_close_container(v, &list);
        };

        entry(&dict, "streams", "a(ua{sv})", addStreams);
    }

    dbus_message_iter_close_container(&it, &dict);
    dbus_connection_send(m_c, message, nullptr);
    dbus_message_unref(message);
}

#endif
