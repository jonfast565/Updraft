#pragma once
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
#include <utility>
#include <variant>
#include <vector>

namespace updraft::desk
{

// A file descriptor that closes itself.
class Fd
{
public:
    Fd() = default;

    explicit Fd(int fd)
        : m_fd(fd)
    {}

    ~Fd() { reset(); }

    Fd(Fd&& o) noexcept
        : m_fd(o.release())
    {}

    Fd& operator=(Fd&& o) noexcept
    {
        if (this != &o)
        {
            reset();
            m_fd = o.release();
        }

        return *this;
    }

    int get() const { return m_fd; }

    int release() { return std::exchange(m_fd, -1); }

    explicit operator bool() const { return m_fd >= 0; }

private:
    void reset();
    int m_fd = -1;
};

// The arguments of a call, in order, typed as D-Bus wants them.
struct BusArg
{
    struct Path
    {
        std::string value;
    };

    using Option = std::variant<bool, std::int32_t, std::uint32_t, std::string>;
    using Options = std::vector<std::pair<std::string, Option>>; // a{sv}
    using Value = std::variant<std::string, Path, std::int32_t, std::uint32_t, double, Options>;
};

using BusArgs = std::vector<BusArg::Value>;

// A message's arguments as JSON (variants unwrapped, a dictionary with text keys as an object, a file descriptor as
// its place in `fds`), so what reads portal replies needs no D-Bus.
struct BusMessage
{
    base::Json args = base::Json::Array{};
    std::vector<Fd> fds;
    static BusMessage read(DBusMessage* m);
};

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
    std::atomic<bool> m_on{ true }, m_lost{ false };
    std::thread m_thread;
};

} // namespace updraft::desk
