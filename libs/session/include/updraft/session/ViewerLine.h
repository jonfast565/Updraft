// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerLine.h                                                                        |
// | Description: The console's side of a session, up to what is said in it: it checks which machine  |
// |              answered before anything is asked of it.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/sealed/Handshake.h"
#include "updraft/sealed/Link.h"
#include "updraft/session/Export.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::session
{

// The console's side of a session, up to what is said in it: it checks which machine answered before anything is asked
// of it.
class UPDRAFT_SESSION_EXPORT ViewerLine
{
public:
    using Clock = std::chrono::steady_clock;

    struct Options
    {
        fleet::SessionProof::Use use;
        std::string session;
        std::string machineId;
        sealed::Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey;         // the machine's, when it is known whose it is; "" = it isn't: see confirm()
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Events
    {
        // What answered: its key, and six digits made from the session's secret. `known`: it is the expected key. If
        // not, anyone between the two could have answered, so nothing starts there until confirm().
        std::function<void(const std::string& machineKey, const std::string& code, bool known)> answered;
        std::function<void()> ready; // the machine is the right one: say so to it
        std::function<void(const std::string&)> received;
        std::function<std::string(std::uint64_t stamp)> ping; // the message that asks for the stamp back: see pong()
        std::function<std::string()> bye;                     // the last message, when this side ends it
        // Once, unless closed first: the machine's reason, or disconnected, tampered, protocol, timeout,
        // not-the-machine (a bad signature), key-changed (another key than the expected one).
        std::function<void(const std::string& reason)> ended;
    };

    ViewerLine(std::unique_ptr<sealed::Link> link, Options options, Events events);

    ~ViewerLine() { close(); }

    ViewerLine(const ViewerLine&) = delete;
    ViewerLine& operator=(const ViewerLine&) = delete;

    void start();
    void close();                        // the owner's destructor calls it first: no event runs once it returned
    void end(const std::string& reason); // any thread, as all below; the first reason stands
    bool over() const;
    void confirm();     // someone made sure that this is the machine
    bool ready() const; // it was confirmed, or known
    void send(std::string_view plain);

    void pong(std::uint64_t stamp) { m_roundTrip = double(micros() - std::min(stamp, micros())) / 1000; }

    double roundTripMs() const { return m_roundTrip; }

private:
    void run();
    void received(const std::string& message);
    void hello(const std::string& message);

    static std::uint64_t micros()
    {
        return std::uint64_t(
            std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count());
    }

    std::unique_ptr<sealed::Link> m_link;
    Options m_opt;
    Events m_events;

    std::mutex m_sendLock;
    std::optional<sealed::Handshake::Keys> m_secure;

    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::string m_reason;
    bool m_answered = false;
    bool m_ready = false;
    bool m_silent = false;
    Clock::time_point m_heard{};
    Clock::time_point m_pinged{};

    std::atomic<double> m_roundTrip{ 0 };
    base::ThreadHandle m_thread;
};

} // namespace updraft::session
