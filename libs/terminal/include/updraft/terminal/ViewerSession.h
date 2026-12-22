#pragma once
#include "updraft/sealed/Channel.h"
#include "updraft/sealed/Link.h"
#include "updraft/terminal/Wire.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

namespace updraft::terminal {

// The console's side of one terminal. It checks which machine answered before the shell is started there. Events come on
// the session's threads.
class UPDRAFT_TERMINAL_EXPORT ViewerSession {
public:
    using Clock = std::chrono::steady_clock;
    static constexpr std::size_t kMaxPending = 8 * 1024 * 1024;   // typed or pasted, and not taken yet
    struct Options {
        std::string session, machineId;
        sealed::Handshake::KeyPair keys;        // the one the grant names
        std::string pinnedKey;                  // the machine's key from an earlier session; "" = none: see confirm()
        int cols = 80, rows = 24;
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };
    struct Events {
        // What answered: its key, and six digits made from the session's secret. `known`: it is the pinned key. If not,
        // anyone between the two could have answered, so nothing starts there until confirm().
        std::function<void(const std::string &machineKey, const std::string &code, bool known)> answered;
        std::function<void(const Messages::Welcome &)> welcome;
        std::function<void(const std::string &)> output;   // call consumed() once it was dealt with
        // Once, unless the session is destroyed first: the machine's reason, or disconnected, tampered, protocol, timeout,
        // not-the-machine (a bad signature), key-changed (the key differs from the pinned one).
        std::function<void(const std::string &reason, std::optional<int> exitCode)> ended;
    };

    ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession &) = delete;
    ViewerSession &operator=(const ViewerSession &) = delete;

    void start();
    void end() { stop("ended-by-viewer"); }     // any thread, as are the next four
    void confirm();                             // someone made sure that this is the machine, so the shell may start
    bool input(std::string_view data);          // false when it is not running or far behind; then none of it is sent
    void resize(int cols, int rows);
    void consumed(std::size_t bytes);           // of output; the machine sends more only then
    double roundTripMs() const { return m_roundTrip; }
    std::string changedKey() const;             // after key-changed: the key that answered

private:
    void run();
    void received(const std::string &message);
    void hello(const std::string &message);
    void on(const Messages::Welcome &m);
    void on(const Messages::Output &m);
    void on(const Messages::Ack &m);
    void on(const Messages::Pong &m);
    void on(const Messages::Exit &m);
    void on(const Messages::Bye &m) { stop(m.reason.empty() ? "ended" : m.reason); }
    template <class T> void on(const T &) { stop("protocol"); }   // only a console sends these
    void stop(const std::string &reason);
    void pump();                                // as much input as the machine takes
    void post(const Wire::Any &m);
    static std::uint64_t micros() { return std::uint64_t(std::chrono::duration_cast<std::chrono::microseconds>(Clock::now().time_since_epoch()).count()); }

    std::unique_ptr<sealed::Link> m_link;
    Options m_opt;
    Events m_events;

    std::mutex m_sendLock;
    std::mutex m_ackLock;   // taken before the others
    std::optional<sealed::Handshake::Keys> m_secure;

    std::mutex m_pumpLock;                      // input goes out in order; taken before m_lock
    mutable std::mutex m_lock;
    std::condition_variable m_wake;
    std::string m_reason, m_changedKey, m_pending;
    std::optional<int> m_exitCode;
    bool m_answered = false, m_ready = false, m_live = false;
    std::uint64_t m_sent = 0, m_acked = 0;          // of input
    std::uint64_t m_received = 0, m_consumed = 0;   // of output
    Clock::time_point m_heard{}, m_pinged{};

    std::atomic<double> m_roundTrip{0};
    std::atomic<bool> m_silent{false};
    std::thread m_thread;
};

} // namespace updraft::terminal
