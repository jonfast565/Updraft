// +--------------------------------------------------------------------------------------------------+
// | File:        Bus.h                                                                               |
// | Description: One private D-Bus connection (libdbus, used under its AFL-2.1 licence) with a       |
// |              thread that reads it.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "BusArg.h"
#include "BusMessage.h"
#include "updraft/base/Json.h"

#include <dbus/dbus.h>
#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace updraft::desk
{

using BusArgs = std::vector<BusArg::Value>;

// One private D-Bus connection (libdbus, used under its AFL-2.1 licence) with a thread that reads it. Calls may come
// from any thread and wait for their own answer.
class Bus
{
public:
    struct Reply
    {
        bool ok = false;
        std::string error; // the error's name and text
        BusMessage message;
    };

    using SignalFn = std::function<void(const std::string& path, const std::string& member, const base::Json& args)>;

    // `address`: "" = the user's session bus.
    static std::unique_ptr<Bus> open(const std::string& address, std::string* err);
    ~Bus();
    Bus(const Bus&) = delete;
    Bus& operator=(const Bus&) = delete;

    const std::string& name() const { return m_name; } // ":1.42"

    void listen(const std::string& rule,
                SignalFn f); // `f` runs on the bus's thread; the last one set gets every signal
    Reply call(const std::string& to, const std::string& path, const std::string& interface, const std::string& method,
               const BusArgs& args, int timeoutMs = 10000);
    // Without waiting for an answer.
    bool send(const std::string& to, const std::string& path, const std::string& interface, const std::string& method,
              const BusArgs& args);

private:
    explicit Bus(DBusConnection* c);
    void run();
    void take(DBusMessage* m);
    static DBusMessage* message(const std::string& to, const std::string& path, const std::string& interface,
                                const std::string& method, const BusArgs& args);

    DBusConnection* m_c;
    std::string m_name;
    std::mutex m_lock;
    std::condition_variable m_arrived;
    std::map<std::uint32_t, Reply> m_replies; // by the serial of their call
    std::map<std::uint32_t, bool> m_waiting;
    SignalFn m_onSignal;
    std::atomic<bool> m_on{ true };
    std::atomic<bool> m_lost{ false };
    std::thread m_thread;
};

} // namespace updraft::desk
