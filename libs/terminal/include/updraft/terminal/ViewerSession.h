// +--------------------------------------------------------------------------------------------------+
// | File:        ViewerSession.h                                                                     |
// | Description: The console's side of one terminal.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/session/ViewerLine.h"
#include "updraft/terminal/Messages.h"
#include "updraft/terminal/Wire.h"

#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::terminal
{

// The console's side of one terminal. It checks which machine answered before the shell is started there. Events come
// on the session's threads.
class UPDRAFT_TERMINAL_EXPORT ViewerSession
{
public:
    static constexpr std::size_t kMaxPending = 8 * 1024 * 1024; // typed or pasted, and not taken yet

    struct Options
    {
        std::string session;
        std::string machineId;
        sealed::Handshake::KeyPair keys; // the one the grant names
        std::string expectedKey;         // the machine's, when it is known whose it is; "" = it isn't: see confirm()
        int cols = 80;
        int rows = 24;
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Events
    {
        std::function<void(const std::string& machineKey, const std::string& code, bool known)>
            answered; // as ViewerLine's
        std::function<void(const Messages::Welcome&)> welcome;
        std::function<void(const std::string&)> output; // call consumed() once it was dealt with
        // Once, unless the session is destroyed first; ViewerLine has the reasons.
        std::function<void(const std::string& reason, std::optional<int> exitCode)> ended;
    };

    ViewerSession(std::unique_ptr<sealed::Link> link, Options options, Events events);
    ~ViewerSession();
    ViewerSession(const ViewerSession&) = delete;
    ViewerSession& operator=(const ViewerSession&) = delete;

    void start() { m_line.start(); }

    void end() { m_line.end("ended-by-viewer"); } // any thread, as are the next four

    void confirm() { m_line.confirm(); } // someone made sure that this is the machine, so the shell may start

    bool input(std::string_view data); // false when it is not running or far behind; then none of it is sent
    void resize(int cols, int rows);
    void consumed(std::size_t bytes); // of output; the machine sends more only then

    double roundTripMs() const { return m_line.roundTripMs(); }

private:
    session::ViewerLine::Events events();
    void ready();
    void received(const std::string& plain);
    void on(const Messages::Welcome& m);
    void on(const Messages::Output& m);
    void on(const Messages::Ack& m);

    void on(const Messages::Pong& m) { m_line.pong(m.stamp); }

    void on(const Messages::Exit& m);

    void on(const Messages::Bye& m) { m_line.end(m.reason.empty() ? "ended" : m.reason); }

    template <class T>
    void on(const T&)
    {
        m_line.end("protocol");
    } // only a console sends these

    void pump(); // as much input as the machine takes

    void post(const Wire::Any& m) { m_line.send(Wire::encode(m)); }

    Options m_opt;
    Events m_events;

    std::mutex m_ackLock;  // taken before the others
    std::mutex m_pumpLock; // input goes out in order; taken before m_lock
    std::mutex m_lock;
    std::string m_pending;
    std::optional<int> m_exitCode;
    bool m_live = false;
    // of input
    std::uint64_t m_sent = 0;
    std::uint64_t m_acked = 0;
    // of output
    std::uint64_t m_received = 0;
    std::uint64_t m_consumed = 0;

    session::ViewerLine m_line;
};

} // namespace updraft::terminal
