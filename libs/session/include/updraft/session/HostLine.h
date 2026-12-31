// +--------------------------------------------------------------------------------------------------+
// | File:        HostLine.h                                                                          |
// | Description: The machine's side of a session, up to what is said in it: it proves which machine  |
// |              it is, opens and seals the messages, and ends the session when it is over.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/sealed/Handshake.h"
#include "updraft/sealed/Link.h"
#include "updraft/session/Export.h"

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::session
{

// The machine's side of a session, up to what is said in it: it proves which machine it is, opens and seals the
// messages, and ends the session when it is over. What the messages mean is its owner's, who begins only once the
// holder of the grant's key says that it recognised the machine.
class UPDRAFT_SESSION_EXPORT HostLine
{
public:
    using Clock = std::chrono::steady_clock;

    struct Limits
    {
        std::chrono::milliseconds longest = std::chrono::minutes(30);
        std::chrono::milliseconds joinWithin = std::chrono::minutes(2); // for the console to appear
        std::chrono::milliseconds compareWithin =
            std::chrono::minutes(10); // and then for the operator to compare the keys
        std::chrono::milliseconds quietEnd = std::chrono::seconds(12);
    };

    struct Options
    {
        fleet::SessionProof::Use use;
        std::string session;
        std::string viewerKey;
        std::string machineId;
        Limits limits;
    };

    struct Identity
    {
        std::string machineKey;
        std::string signature;
    };

    struct Events
    {
        std::function<void(const std::string&)>
            received;                   // the link's thread; never blocks, or the other side is not heard
        std::function<void()> begin;    // the line's own thread, after begin()
        std::function<void()> stopping; // whoever ends it, once: never blocks
        // The line's own thread, once: everything it ran is gone when this returns. What it gives is the last message.
        std::function<std::string(const std::string& reason)> finish;
        std::function<void()> ended; // the last of all; not after close()
    };

    HostLine(Options options, Events events);

    ~HostLine() { close(); }

    HostLine(const HostLine&) = delete;
    HostLine& operator=(const HostLine&) = delete;

    const std::string& publicKey() const { return m_keys.publicKey; }

    void start(Identity identity, std::unique_ptr<sealed::Link> link);
    void close();                        // the owner's destructor calls it first: no event runs once it returned
    void end(const std::string& reason); // any thread; the first reason stands
    bool over() const;
    void begin();                      // the machine was recognised
    void setLive();                    // the time that was allowed runs from here
    int seconds() const;               // since then
    void send(std::string_view plain); // any thread

private:
    void run();
    bool wait(); // until something happens; false when the session is over
    std::string overdue(Clock::time_point now) const;
    void finish();
    void received(const std::string& message);

    Options m_opt;
    Events m_events;
    sealed::Handshake::KeyPair m_keys;
    Identity m_identity;
    std::unique_ptr<sealed::Link> m_link;

    std::mutex m_sendLock; // the channel's order is the network's order
    std::optional<sealed::Handshake::Keys> m_secure;

    mutable std::mutex m_lock; // the rest, below
    std::condition_variable m_wake;
    std::string m_reason;
    bool m_begin = false;
    bool m_silent = false;
    Clock::time_point m_began{};
    Clock::time_point m_joined{};
    Clock::time_point m_live{};
    Clock::time_point m_heard{};
    base::ThreadHandle m_thread;
};

} // namespace updraft::session
