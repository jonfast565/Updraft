// +--------------------------------------------------------------------------------------------------+
// | File:        AsyncClient.h                                                                       |
// | Description: A non-blocking IPC client on an io::Reactor, for programs with an event loop (the   |
// |              agent window): calls are answered through callbacks, matched by request id, and     |
// |              events arrive as they come.                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Reactor.h"
#include "updraft/ipc/Export.h"
#include "updraft/ipc/LineSplitter.h"
#include "updraft/ipc/Peer.h"
#include "updraft/ipc/Reply.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft::ipc
{

// A non-blocking IPC client on an io::Reactor, for programs with an event loop (the agent window): calls are answered
// through callbacks, matched by request id, and events arrive as they come. Names resolve as for ipc::Client. Every
// callback runs on the reactor's thread; one may destroy the client. Once the connection closes (the server went, it
// sent an over-long line, or the client queued more than Server::kMaxQueued bytes for it), every pending call fails
// with "connection closed" and onClosed runs; close() fails pending calls the same way without onClosed.
// Windows: a byte-mode pipe polled on a timer (written, not verified).
class UPDRAFT_IPC_EXPORT AsyncClient
{
public:
    using EventFn = std::function<void(const std::string& name, const base::Json& params)>;
    using ReplyFn = std::function<void(Reply)>;

    explicit AsyncClient(io::Reactor& reactor);
    ~AsyncClient();
    AsyncClient(const AsyncClient&) = delete;
    AsyncClient& operator=(const AsyncClient&) = delete;

    // A local socket connects at once: false (with *err) when nothing listens under `name`, or when the server is not
    // who it should be (ServerCheck); then nothing was sent to it.
    bool connect(const std::string& name, std::string* err);

    bool connected() const { return m_channel != nullptr; }

    void close();

    const Peer& server() const { return m_server; } // who serves the connection, from the operating system

    void setServerLookup(std::function<Peer(std::intptr_t)> f) { m_serverOf = std::move(f); } // tests

    void call(const std::string& method, const base::Json& params, ReplyFn done);

    void onEvent(EventFn f) { m_onEvent = std::move(f); }

    void onClosed(std::function<void()> f) { m_onClosed = std::move(f); }

    class Channel; // the platform connection (src/AsyncClient.cpp)

private:
    void readable();
    void writable();
    void dispatch(const std::string& line);
    void lost();
    void failPending();

    io::Reactor& m_reactor;
    std::unique_ptr<Channel> m_channel;
    std::function<Peer(std::intptr_t)> m_serverOf = &Peer::server;
    Peer m_server;
    std::string m_out; // queued for the server
    LineSplitter m_lines;
    std::map<std::int64_t, ReplyFn> m_pending;
    std::int64_t m_nextId = 1;
    EventFn m_onEvent;
    std::function<void()> m_onClosed;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); // expires with the client: callbacks may delete it
};

} // namespace updraft::ipc
