// +--------------------------------------------------------------------------------------------------+
// | File:        HostSession.h                                                                       |
// | Description: The machine's side of one terminal: it proves which machine it is, and starts the   |
// |              shell only once the holder of the grant's key says that it recognised the machine.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/session/HostLine.h"
#include "updraft/terminal/Messages.h"
#include "updraft/terminal/Pty.h"
#include "updraft/terminal/Shell.h"
#include "updraft/terminal/Wire.h"

#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>

namespace updraft::terminal
{

// The machine's side of one terminal: it proves which machine it is, and starts the shell only once the holder of the
// grant's key says that it recognised the machine. Whatever ends the session ends the shell. It runs on its own
// threads; events come on them too.
class UPDRAFT_TERMINAL_EXPORT HostSession
{
public:
    struct Options
    {
        std::string session;
        std::string viewerKey;
        std::string machineId;
        Shell shell;
        base::Environment environment; // clean; Shell::environment() adds to it
        session::HostLine::Limits limits;
    };

    using Identity = session::HostLine::Identity;

    struct Summary
    {
        std::string reason; // exited, ended-by-viewer, ended-here, expired, disconnected, timeout, tampered, start, ...
        bool started = false; // the shell ran
        int seconds = 0;
        // bytes: how much, never what
        std::uint64_t typed = 0;
        std::uint64_t printed = 0;
        std::optional<int> exitCode;
    };

    struct Events
    {
        std::function<void()> live;                // the shell runs
        std::function<void(const Summary&)> ended; // once, unless the session is destroyed first
    };

    HostSession(Options options, Events events);
    ~HostSession();
    HostSession(const HostSession&) = delete;
    HostSession& operator=(const HostSession&) = delete;

    const std::string& publicKey() const { return m_line.publicKey(); }

    void start(Identity identity, std::unique_ptr<sealed::Link> link)
    {
        m_line.start(std::move(identity), std::move(link));
    }

    void end(const std::string& reason) { m_line.end(reason); } // any thread; the first reason stands

private:
    session::HostLine::Events events();
    void startShell();
    void readShell(); // threads of their own: the shell may block either
    void writeShell();
    void stopping();
    std::string finish(const std::string& reason);

    void received(const std::string& message);
    void on(const Messages::Ready& m);
    void on(const Messages::Resize& m);
    void on(const Messages::Input& m);
    void on(const Messages::Ack& m);

    void on(const Messages::Ping& m)
    {
        send(Messages::Pong
        {
            m.stamp
        });
    }

    void on(const Messages::Bye&) { end("ended-by-viewer"); }

    template <class T>
    void on(const T&)
    {
        end("protocol");
    } // only a machine sends these

    void send(const Wire::Any& m) { m_line.send(Wire::encode(m)); }

    Options m_opt;
    Events m_events;

    std::mutex m_lock; // the rest, up to the summary
    std::condition_variable m_wake;
    bool m_over = false;
    std::optional<Messages::Ready> m_ready; // the terminal's size, from Ready on
    std::shared_ptr<Pty> m_pty;
    std::string m_input;          // not yet given to the shell
    std::uint64_t m_received = 0; // of input, all told
    // of output
    std::uint64_t m_sent = 0;
    std::uint64_t m_acked = 0;
    Summary m_summary;

    base::ThreadHandle m_reader;
    base::ThreadHandle m_writer;
    session::HostLine m_line;
};

} // namespace updraft::terminal
