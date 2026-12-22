#pragma once
#include "updraft/sealed/Channel.h"
#include "updraft/sealed/Link.h"
#include "updraft/terminal/Pty.h"
#include "updraft/terminal/Wire.h"

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

namespace updraft::terminal {

// The machine's side of one terminal: it proves which machine it is, and starts the shell only once the holder of the
// grant's key says that it recognised the machine. Whatever ends the session ends the shell. It runs on its own threads;
// events come on them too.
class UPDRAFT_TERMINAL_EXPORT HostSession {
public:
    using Clock = std::chrono::steady_clock;
    struct Options {
        std::string session, viewerKey, machineId;
        Shell shell;
        base::Environment environment;                                     // clean; Shell::environment() adds to it
        std::chrono::milliseconds longest = std::chrono::minutes(30);
        std::chrono::milliseconds joinWithin = std::chrono::minutes(2);     // for the console to appear
        std::chrono::milliseconds compareWithin = std::chrono::minutes(10); // and then for the operator to compare the keys
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };
    struct Identity { std::string machineKey, signature; };
    struct Summary {
        std::string reason;                // exited, ended-by-viewer, ended-here, expired, disconnected, timeout, tampered, start, ...
        bool started = false;              // the shell ran
        int seconds = 0;
        std::uint64_t typed = 0, printed = 0;   // bytes: how much, never what
        std::optional<int> exitCode;
    };
    struct Events {
        std::function<void()> live;                  // the shell runs
        std::function<void(const Summary &)> ended;  // once, unless the session is destroyed first
    };

    HostSession(Options options, Events events);
    ~HostSession();
    HostSession(const HostSession &) = delete;
    HostSession &operator=(const HostSession &) = delete;

    const std::string &publicKey() const { return m_keys.publicKey; }
    void start(Identity identity, std::unique_ptr<sealed::Link> link);
    void end(const std::string &reason);             // any thread; the first reason stands

private:
    void run();
    bool wait();                                     // until something happens; false when the session is over
    std::string overdue(Clock::time_point now) const;
    void startShell();
    void readShell();                                // threads of their own: the shell may block either
    void writeShell();
    void finish();

    void received(const std::string &message);
    void on(const Messages::Ready &m);
    void on(const Messages::Resize &m);
    void on(const Messages::Input &m);
    void on(const Messages::Ack &m);
    void on(const Messages::Ping &m) { send(Messages::Pong{m.stamp}); }
    void on(const Messages::Bye &) { end("ended-by-viewer"); }
    template <class T> void on(const T &) { end("protocol"); }   // only a machine sends these
    void send(const Wire::Any &m);

    Options m_opt;
    Events m_events;
    sealed::Handshake::KeyPair m_keys;
    Identity m_identity;
    std::unique_ptr<sealed::Link> m_link;

    std::mutex m_sendLock;                           // the channel's order is the network's order
    std::optional<sealed::Handshake::Keys> m_secure;

    mutable std::mutex m_lock;                       // the rest, below
    std::condition_variable m_wake;
    std::string m_reason;
    std::optional<Messages::Ready> m_ready;          // the terminal's size, from Ready on
    bool m_starting = false;                         // Ready came, the shell is still to be started
    std::shared_ptr<Pty> m_pty;
    std::string m_input;                             // not yet given to the shell
    std::uint64_t m_received = 0;                    // of input, all told
    std::uint64_t m_sent = 0, m_acked = 0;           // of output
    Clock::time_point m_began{}, m_joined{}, m_live{}, m_heard{};
    Summary m_summary;

    std::atomic<bool> m_silent{false};
    std::thread m_reader, m_writer, m_thread;
};

} // namespace updraft::terminal
