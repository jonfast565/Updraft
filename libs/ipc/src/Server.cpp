#include "updraft/ipc/Server.h"
#include "updraft/ipc/Client.h"

#include <utility>
#include <algorithm>
#include <chrono>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <sddl.h>
#else
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace updraft::ipc
{

Server::Server(io::Reactor& reactor, PeerHandler handler)
    : m_reactor(reactor),
      m_handler(std::move(handler))
{}

Server::Server(io::Reactor& reactor, Handler handler)
    : Server(reactor, PeerHandler(
                          [handler = std::move(handler)](const std::string& m, const base::Json& p, const Peer&)
                          {
                              return handler(m, p);
                          }))
{}

Server::~Server()
{
    m_gone = {};

    while (!m_conns.empty())
    {
        drop(m_conns.begin()->first);
    }

    closeListener();
}

bool Server::listen(const std::string& name, bool allowGroup, std::string* err)
{
    if (m_listener != -1)
    {
        if (err)
        {
            *err = "already listening on " + m_path;
        }

        return false;
    }

    return openListener(name, allowGroup, err);
}

Server::Conn* Server::find(ConnId id)
{
    const auto it = m_conns.find(id);
    return it == m_conns.end() ? nullptr : it->second.get();
}

bool Server::admits(const Peer& peer) const
{
    if (m_admit && !m_admit(peer).empty())
    {
        return false;
    }

    if (spared(peer))
    {
        return true;
    }

    std::size_t all = 0, same = 0;

    for (const auto& [id, c] : m_conns)
    {
        if (spared(c->peer))
        {
            continue;
        }

        ++all;
        same += c->peer.user == peer.user ? 1 : 0;
    }

    return (!m_total || all < m_total) && (!m_perUser || same < m_perUser);
}

void Server::adopt(std::intptr_t handle)
{
    auto c = std::make_unique<Conn>();
    c->handle = handle;
    c->peer = m_peerOf(handle); // looked up once, when the peer connects

    if (!admits(c->peer))
    {
        return hangUp(handle);
    }

    m_conns.emplace(m_nextId++, std::move(c));
#ifndef _WIN32
    const ConnId id = m_nextId - 1;
    m_conns[id]->watch = m_reactor.watch(int(handle), io::Reactor::Read,
                                         [this, id](int ready)
                                         {
                                             if (ready & io::Reactor::Write)
                                             {
                                                 flush(id);
                                             }

                                             if (ready & io::Reactor::Read)
                                             {
                                                 readFrom(id);
                                             }
                                         });
#endif
}

void Server::onInput(ConnId id, const std::string& bytes)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    std::vector<std::string> lines;
    const bool fits = c->lines.feed(bytes, &lines);

    for (const std::string& l : lines)
    {
        if (!find(id))
        {
            return; // a handler or a broadcast dropped it
        }

        dispatch(id, l);
    }

    if (!fits)
    {
        drop(id);
    }
}

void Server::dispatch(ConnId id, const std::string& line)
{
    const auto req = Protocol::parseRequest(line);

    if (!req)
    {
        return send(id, Protocol::malformed());
    }

    const Peer peer = find(id)->peer; // copied: the handler may drop this connection
    const std::string denied = m_authorize ? m_authorize(req->method, peer) : std::string();
    const Reply r = denied.empty() ? m_handler(req->method, req->params, peer) : Reply::fail(denied);
    if (find(id))
    {
        send(id, Protocol::response(req->id, r));
    }
}

void Server::send(ConnId id, const std::string& bytes)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    if (c->out.size() + bytes.size() > kMaxQueued)
    {
        return drop(id); // it stopped reading
    }

    c->out += bytes;
    flush(id);
}

void Server::broadcast(const std::string& event, const base::Json& params)
{
    const std::string line = Protocol::event(event, params);
    // sending can drop a connection: walk a snapshot of ids, never the map itself
    std::vector<ConnId> ids;

    for (const auto& entry : m_conns)
    {
        ids.push_back(entry.first);
    }

    for (const ConnId id : ids)
    {
        send(id, line);
    }
}

#ifdef _WIN32
// ---------- Windows: non-blocking pipe instances, polled on the reactor ----------

namespace
{

constexpr auto kPoll = std::chrono::milliseconds(20);
// A non-blocking write larger than the pipe's buffer takes nothing at all: write in pieces that fit.
constexpr DWORD kPipeBuffer = 64 * 1024;

bool administrator()
{
    BYTE sid[SECURITY_MAX_SID_SIZE];
    DWORD size = sizeof sid;
    BOOL member = FALSE;
    return CreateWellKnownSid(WinBuiltinAdministratorsSid, nullptr, sid, &size) &&
           CheckTokenMembership(nullptr, sid, &member) && member;
}

HANDLE pipeInstance(const std::string& path, bool allowGroup, bool first)
{
    // owner-only: SYSTEM and the creating user; system daemons: also every authenticated user, who are then held to
    // the authorizer (read-only methods only). They may read and write, but not add an instance of the pipe (0x4, which
    // GENERIC_WRITE includes): that would let them answer in the agent's place
    // An elevated agent's owner may be a person, whose other programs are not elevated: nothing more for them.
    const char* sddl = !allowGroup       ? "D:P(A;;GA;;;SY)(A;;GA;;;OW)"
                       : administrator() ? "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;RC;;;OW)(A;;0x0012019B;;;AU)"
                                         : "D:P(A;;GA;;;SY)(A;;GA;;;BA)(A;;GA;;;OW)(A;;0x0012019B;;;AU)";
    PSECURITY_DESCRIPTOR sd = nullptr;

    if (!ConvertStringSecurityDescriptorToSecurityDescriptorA(sddl, SDDL_REVISION_1, &sd, nullptr))
    {
        return INVALID_HANDLE_VALUE;
    }

    SECURITY_ATTRIBUTES sa{ sizeof sa, sd, FALSE };
    const DWORD open = PIPE_ACCESS_DUPLEX | (first ? FILE_FLAG_FIRST_PIPE_INSTANCE : 0);
    HANDLE h = CreateNamedPipeA(path.c_str(), open,
                                PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_NOWAIT | PIPE_REJECT_REMOTE_CLIENTS,
                                PIPE_UNLIMITED_INSTANCES, kPipeBuffer, kPipeBuffer, 0, &sa);
    LocalFree(sd);
    return h;
}

} // namespace

bool Server::openListener(const std::string& name, bool allowGroup, std::string* err)
{
    m_path = "\\\\.\\pipe\\" + name;
    HANDLE h = pipeInstance(m_path, allowGroup, true);

    if (h == INVALID_HANDLE_VALUE)
    {
        if (err)
        {
            *err = "cannot create " + m_path + " (error " + std::to_string(GetLastError()) + ")";
        }

        return false;
    }

    m_listener = std::intptr_t(h);
    m_allowGroup = allowGroup; // for the next instances
    m_listenWatch = m_reactor.after(kPoll,
                                    [this]
                                    {
                                        poll();
                                    });
    return true;
}

void Server::hangUp(std::intptr_t handle)
{
    DisconnectNamedPipe(HANDLE(handle));
    CloseHandle(HANDLE(handle));
}

void Server::poll()
{
    acceptPending();
    std::vector<ConnId> ids;

    for (const auto& entry : m_conns)
    {
        ids.push_back(entry.first);
    }

    for (const ConnId id : ids)
    {
        readFrom(id);
        flush(id);
    }

    m_listenWatch = m_reactor.after(kPoll,
                                    [this]
                                    {
                                        poll();
                                    });
}

void Server::closeListener()
{
    if (m_listenWatch)
    {
        m_reactor.cancel(m_listenWatch);
    }

    m_listenWatch = 0;

    if (m_listener != -1)
    {
        CloseHandle(HANDLE(m_listener));
    }

    m_listener = -1;
}

void Server::acceptPending()
{
    if (m_listener == -1)
    {
        return;
    }

    if (ConnectNamedPipe(HANDLE(m_listener), nullptr) || GetLastError() != ERROR_PIPE_CONNECTED)
    {
        if (GetLastError() == ERROR_NO_DATA)
        {
            DisconnectNamedPipe(HANDLE(m_listener)); // came and went
        }

        return;
    }

    const std::intptr_t connected = m_listener;
    m_listener = std::intptr_t(pipeInstance(m_path, m_allowGroup, false));

    if (HANDLE(m_listener) == INVALID_HANDLE_VALUE)
    {
        m_listener = -1;
    }

    adopt(connected);
}

void Server::readFrom(ConnId id)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    std::string got;
    char buf[64 * 1024];
    for (;;)
    {
        DWORD n = 0;
        if (ReadFile(HANDLE(c->handle), buf, sizeof buf, &n, nullptr) && n > 0)
        {
            if (!std::exchange(c->proven, true) && !Peer::stillWrites(c->handle, c->peer))
            {
                return drop(id);
            }

            got.append(buf, n);

            if (got.size() > kMaxLine)
            {
                return onInput(id, got); // what is left signals again
            }

            continue; // only a read that failed says why
        }

        const DWORD e = GetLastError();

        if (!got.empty())
        {
            onInput(id, got);
        }

        if (e != ERROR_NO_DATA && find(id))
        {
            drop(id);
        }

        return;
    }
}

void Server::flush(ConnId id)
{
    Conn* c = find(id);
    while (c && !c->out.empty())
    {
        DWORD n = 0;

        const DWORD piece = DWORD(std::min<std::size_t>(c->out.size(), kPipeBuffer));
        if (!WriteFile(HANDLE(c->handle), c->out.data(), piece, &n, nullptr))
        {
            return drop(id);
        }

        if (n == 0)
        {
            return; // the pipe is full: next poll
        }

        c->out.erase(0, n);
    }
}

void Server::drop(ConnId id)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    DisconnectNamedPipe(HANDLE(c->handle));
    CloseHandle(HANDLE(c->handle));
    m_conns.erase(id);

    if (m_gone)
    {
        m_gone();
    }
}
#else
// ---------- POSIX: a Unix socket, watched on the reactor ----------

namespace
{

std::string sysError(const std::string& what)
{
    return what + ": " + std::strerror(errno);
}

// Close-on-exec (installers the agent starts never inherit it), non-blocking, and no SIGPIPE where the socket can say so.
void prepare(int fd)
{
    ::fcntl(fd, F_SETFD, FD_CLOEXEC);
    ::fcntl(fd, F_SETFL, ::fcntl(fd, F_GETFL) | O_NONBLOCK);
#ifdef SO_NOSIGPIPE
    const int one = 1;
    ::setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &one, sizeof one);
#endif
}

#ifdef MSG_NOSIGNAL
constexpr int kSendFlags = MSG_NOSIGNAL;
#else
constexpr int kSendFlags = 0;
#endif

// Removes an old socket file left by a daemon that died; anything else at the path is not ours to delete.
bool clearStale(const std::string& path, std::string* err)
{
    struct stat st{};

    if (::lstat(path.c_str(), &st) != 0)
    {
        return true;
    }

    if (!S_ISSOCK(st.st_mode))
    {
        if (err)
        {
            *err = path + " exists and is not a socket";
        }

        return false;
    }

    if (::unlink(path.c_str()) == 0)
    {
        return true;
    }

    if (err)
    {
        *err = sysError("cannot remove the old " + path);
    }

    return false;
}

} // namespace

bool Server::openListener(const std::string& name, bool allowGroup, std::string* err)
{
    const std::string path = Client::socketPath(name);
    const std::string dir = path.substr(0, path.find_last_of('/') + 1);
    std::string tmpDir = dir + ".updraft-XXXXXX";
    std::string tmp = tmpDir + "/s"; // the same length once mkdtemp fills in the name
    sockaddr_un addr{};
    const auto fail = [&](std::string why, int fd)
    {
        if (fd != -1)
        {
            ::close(fd);
        }

        ::unlink(tmp.c_str());
        ::rmdir(tmpDir.c_str());

        if (err)
        {
            *err = std::move(why);
        }

        return false;
    };

    if (std::max(path.size(), tmp.size()) >= sizeof addr.sun_path)
    {
        return fail("socket path too long: " + path, -1);
    }

    if (!clearStale(path, err))
    {
        return false;
    }

    // bound inside a fresh 0700 directory and given its mode there, then moved into place: no moment where the socket
    // is reachable with wider permissions
    if (!::mkdtemp(tmpDir.data()))
    {
        return fail(sysError("cannot create a directory next to " + path), -1);
    }

    tmp = tmpDir + "/s";
    std::memcpy(addr.sun_path, tmp.c_str(), tmp.size() + 1);
    addr.sun_family = AF_UNIX;
    const int fd = ::socket(AF_UNIX, SOCK_STREAM, 0);

    if (fd == -1)
    {
        return fail(sysError("socket"), -1);
    }

    prepare(fd);

    if (::bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof addr) != 0)
    {
        return fail(sysError("cannot bind " + path), fd);
    }

    if (::listen(fd, 16) != 0)
    {
        return fail(sysError("cannot listen on " + path), fd);
    }

    if (::chmod(tmp.c_str(), m_openToUsers && allowGroup ? 0777 : allowGroup ? 0770 : 0700) != 0)
    {
        return fail(sysError("cannot set the mode of " + path), fd);
    }

    if (m_owner >= 0 && ::chown(tmp.c_str(), uid_t(m_owner), gid_t(-1)) != 0)
    {
        return fail(sysError("cannot give away " + path), fd);
    }

    if (::rename(tmp.c_str(), path.c_str()) != 0)
    {
        return fail(sysError("cannot move the socket to " + path), fd);
    }

    ::rmdir(tmpDir.c_str());
    struct stat st{};
    m_socketInode = ::lstat(path.c_str(), &st) == 0 ? std::uint64_t(st.st_ino) : 0;
    m_path = path;
    m_listener = fd;
    m_allowGroup = allowGroup;
    m_listenWatch = m_reactor.watch(fd, io::Reactor::Read,
                                    [this](int)
                                    {
                                        acceptPending();
                                    });
    return true;
}

void Server::poll() {}

void Server::hangUp(std::intptr_t handle)
{
    ::close(int(handle));
}

void Server::closeListener()
{
    if (m_listener == -1)
    {
        return;
    }

    m_reactor.unwatch(m_listenWatch);
    ::close(int(m_listener));
    m_listener = -1;

    struct stat st{}; // remove the socket only if it is still the one this server made
    if (m_socketInode && ::lstat(m_path.c_str(), &st) == 0 && std::uint64_t(st.st_ino) == m_socketInode)
    {
        ::unlink(m_path.c_str());
    }
}

void Server::acceptPending()
{
    for (;;)
    {
        const int fd = ::accept(int(m_listener), nullptr, nullptr);

        if (fd == -1)
        {
            if (errno == EINTR)
            {
                continue;
            }

            return; // EAGAIN: nothing more pending (or a transient error: the next readiness retries)
        }

        prepare(fd);
        adopt(fd);
    }
}

void Server::readFrom(ConnId id)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    std::string got;
    char buf[64 * 1024];
    bool closed = false;

    for (;;)
    {
        const ssize_t n = ::recv(int(c->handle), buf, sizeof buf, 0);

        if (n > 0)
        {
            got.append(buf, std::size_t(n));

            if (got.size() > kMaxLine)
            {
                break; // the splitter decides; read the rest next time
            }

            continue;
        }

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        closed = n == 0 || (errno != EAGAIN && errno != EWOULDBLOCK);
        break;
    }

    if (!got.empty())
    {
        onInput(id, got);
    }

    if (closed)
    {
        drop(id); // lines that came before the close were still answered (or tried)
    }
}

void Server::flush(ConnId id)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    while (!c->out.empty())
    {
        const ssize_t n = ::send(int(c->handle), c->out.data(), c->out.size(), kSendFlags);

        if (n > 0)
        {
            c->out.erase(0, std::size_t(n));
            continue;
        }

        if (n < 0 && errno == EINTR)
        {
            continue;
        }

        if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK))
        {
            break;
        }

        return drop(id);
    }

    m_reactor.modify(c->watch, io::Reactor::Read | (c->out.empty() ? 0 : io::Reactor::Write));
}

void Server::drop(ConnId id)
{
    Conn* c = find(id);

    if (!c)
    {
        return;
    }

    m_reactor.unwatch(c->watch);
    ::close(int(c->handle));
    m_conns.erase(id);

    if (m_gone)
    {
        m_gone();
    }
}
#endif

} // namespace updraft::ipc
