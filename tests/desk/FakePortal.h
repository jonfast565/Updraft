// +--------------------------------------------------------------------------------------------------+
// | File:        FakePortal.h                                                                        |
// | Description: Answers like xdg-desktop-portal, as told, and writes down every call.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#ifdef UPDRAFT_TEST_DBUS
#include <algorithm>
#include <unistd.h>
#endif
#include <atomic>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <thread>
#ifdef UPDRAFT_TEST_DBUS
#include <dbus/dbus.h>
#endif

using namespace updraft;
#ifdef UPDRAFT_TEST_DBUS
// Answers like xdg-desktop-portal, as told, and writes down every call.
class FakePortal
{
public:
    std::map<std::string, std::uint32_t> properties
    {
        {
            "ScreenCast.version",
            5
        },
        {
            "ScreenCast.AvailableSourceTypes",
            3
        },
        {
            "ScreenCast.AvailableCursorModes",
            7
        },
        {
            "RemoteDesktop.version",
            2
        },
        {
            "RemoteDesktop.AvailableDeviceTypes",
            7
        }
    };
    std::map<std::string, std::uint32_t> responses; // by method; 0 unless set; 99 = never answers
    std::uint32_t devices = 3;
    bool refuseTokens = false;

    bool start(const std::string& address);

    ~FakePortal() { crash(); }

    void crash(); // gone from the bus without a word

    struct Call
    {
        std::string method;
        std::string path;
        base::Json args;
    };

    std::vector<Call> calls()
    {
        const std::lock_guard guard(m_lock);

        return m_calls;
    }

    std::optional<Call> last(const std::string& method);

    void closeSession()
    {
        DBusMessage* message = dbus_message_new_signal(m_session.c_str(), "org.freedesktop.portal.Session", "Closed");

        dbus_connection_send(m_c, message, nullptr);
        dbus_message_unref(message);
        dbus_connection_flush(m_c);
    }

private:
    void run();

    static void variantU(DBusMessageIter* it, std::uint32_t v)
    {
        DBusMessageIter iter;

        dbus_message_iter_open_container(it, DBUS_TYPE_VARIANT, "u", &iter);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_UINT32, &v);
        dbus_message_iter_close_container(it, &iter);
    }

    static void entry(DBusMessageIter* dict, const char* key, const char* type,
                      const std::function<void(DBusMessageIter*)>& fill);

    static void text(DBusMessageIter* it, const std::string& s)
    {
        const char* p = s.c_str();

        dbus_message_iter_append_basic(it, DBUS_TYPE_STRING, &p);
    }

    static void pair(DBusMessageIter* it, std::int32_t a, std::int32_t b)
    {
        DBusMessageIter iter;

        dbus_message_iter_open_container(it, DBUS_TYPE_STRUCT, nullptr, &iter);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_INT32, &a);
        dbus_message_iter_append_basic(&iter, DBUS_TYPE_INT32, &b);
        dbus_message_iter_close_container(it, &iter);
    }

    void handle(DBusMessage* m);

    void request(DBusMessage* m, DBusMessage* answer, DBusMessageIter* it, const std::string& method,
                 const base::Json& args, const std::string& token);

    void respond(const std::string& path, const std::string& method, std::uint32_t code,
                 const std::string& sessionToken);

    DBusConnection* m_c = nullptr;
    std::mutex m_lock;
    std::vector<Call> m_calls;
    std::string m_session;
    std::atomic<bool> m_on{ true };
    std::thread m_thread;
};

#endif
