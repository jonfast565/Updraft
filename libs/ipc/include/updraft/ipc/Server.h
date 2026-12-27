// +--------------------------------------------------------------------------------------------------+
// | File:        Server.h                                                                            |
// | Description: The server end of the local-socket RPC (updraftd, and the tray app's embedded       |
// |              agent), on an io::Reactor: an io::EventLoop in the daemon, io::QtReactor under Qt.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/io/Reactor.h"
#include "updraft/ipc/Export.h"
#include "updraft/ipc/LineSplitter.h"
#include "updraft/ipc/Peer.h"
#include "updraft/ipc/Protocol.h"
#include "updraft/ipc/Reply.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft::ipc
{

// The server end of the local-socket RPC (updraftd, and the tray app's embedded agent), on an io::Reactor: an
// io::EventLoop in the daemon, io::QtReactor under Qt. Everything runs on the reactor's thread, the handler included.
// Names resolve as Client::socketPath does (a Unix socket; on Windows, untested, the pipe \\.\pipe\<name>).
//
// The socket is created with its final permissions (bound in a private directory, then moved into place), the
// listener and every connection are close-on-exec, a peer that disconnects mid-write cannot raise SIGPIPE, and a peer
// that stops reading is dropped once kMaxQueued bytes wait for it.
class UPDRAFT_IPC_EXPORT Server
{
public:
    using Handler = std::function<Reply(const std::string& method, const base::Json& params)>;
    using PeerHandler = std::function<Reply(const std::string& method, const base::Json& params,
                                            const Peer& peer)>; // who asks, by the system's word
    // "" = allowed, else the error returned to the peer instead of calling the handler.
    using Authorizer = std::function<std::string(const std::string& method, const Peer& peer)>;
    using PeerLookup = std::function<Peer(std::intptr_t handle)>;
    static constexpr std::size_t kMaxQueued = 4 * kMaxLine;

    Server(io::Reactor& reactor, Handler handler);
    Server(io::Reactor& reactor, PeerHandler handler);
    ~Server();
    Server(const Server&) = delete;
    Server& operator=(const Server&) = delete;

    // `allowGroup`: the socket is also open to the process's primary group (system daemons); otherwise owner-only.
    bool listen(const std::string& name, bool allowGroup, std::string* err);

    // Before listen(): on a machine-wide socket, let every local user connect. What each may do is the authorizer's.
    void setOpenToUsers(bool open) { m_openToUsers = open; }

    // Before listen(), POSIX: the socket is this account's and nobody else can even connect (but root).
    void setOwner(std::int64_t uid) { m_owner = uid; }

    // Who may be connected at all ("" = may), and how many: a peer over a limit, or refused, is hung up on at once.
    using Admission = std::function<std::string(const Peer& peer)>;

    // `spareOwners`: administrators and the server's own account are neither counted nor turned away, so nobody can
    // lock them out.
    void setAdmission(Admission a, std::size_t perUser, std::size_t total, bool spareOwners = false)
    {
        m_spareOwners = spareOwners;
        m_admit = std::move(a);
        m_perUser = perUser;
        m_total = total;
    }

    void setGone(std::function<void()> f) { m_gone = std::move(f); } // after a peer that was let in has left

    void setAuthorizer(Authorizer a) { m_authorize = std::move(a); }

    void setPeerLookup(PeerLookup f) { m_peerOf = std::move(f); } // tests

    void broadcast(const std::string& event, const base::Json& params);

    std::size_t clientCount() const { return m_conns.size(); }

    const std::string& path() const { return m_path; } // the socket (POSIX) or the pipe

private:
    struct Conn
    {
        std::intptr_t handle;
        Peer peer;
        LineSplitter lines;
        bool proven = false; // Windows: see Peer::stillWrites
        std::string out;
        io::Reactor::Id watch = 0;
    };

    using ConnId = std::uint64_t;

    // per platform
    bool openListener(const std::string& name, bool allowGroup, std::string* err);
#ifndef _WIN32
    // A socket that listens at `tmp`, or -1 with the reason, which names `path`: where it is moved to.
    static int boundSocket(const std::string& tmp, const std::string& path, std::string* why);
    std::string putInPlace(const std::string& tmp, const std::string& path, bool allowGroup) const; // "" = done
#endif
    void closeListener();
    void acceptPending();
    void poll(); // Windows: accept, read and write every pipe, then again in a moment
    void readFrom(ConnId id);
    void flush(ConnId id);
    void drop(ConnId id);

    void adopt(std::intptr_t handle);
    bool admits(const Peer& peer) const;

    bool spared(const Peer& peer) const { return m_spareOwners && peer.known && (peer.admin || peer.sameUser); }

    static void hangUp(std::intptr_t handle);
    void onInput(ConnId id, const std::string& bytes);
    void dispatch(ConnId id, const std::string& line);
    void send(ConnId id, const std::string& bytes);
    Conn* find(ConnId id);

    io::Reactor& m_reactor;
    PeerHandler m_handler;
    Authorizer m_authorize;
    PeerLookup m_peerOf = &Peer::of;
    Admission m_admit;
    std::function<void()> m_gone;
    bool m_spareOwners = false;
    // 0 = no limit
    std::size_t m_perUser = 0;
    std::size_t m_total = 0;
    std::intptr_t m_listener = -1;
    io::Reactor::Id m_listenWatch = 0;
    std::uint64_t m_socketInode = 0; // POSIX: the socket file this server made, removed again on close
    bool m_allowGroup = false;
    bool m_openToUsers = false;
    std::int64_t m_owner = -1;
    std::string m_path;
    ConnId m_nextId = 1;
    std::map<ConnId, std::unique_ptr<Conn>> m_conns;
};

} // namespace updraft::ipc
