#include "updraft/desk_relay/RelayServer.h"

#include "updraft/fleet/DesktopGrant.h"

#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace updraft::desk_relay {

using http::WebSocket;

std::optional<RelayPath> RelayPath::parse(std::string_view target)
{
    static constexpr std::string_view kMark = "/v1/desk/";
    const std::size_t at = target.rfind(kMark);
    if (at == std::string_view::npos) return std::nullopt;
    const std::string_view rest = target.substr(at + kMark.size());
    const std::string_view session = rest.substr(0, 32), role = rest.substr(session.size());
    if (!fleet::DesktopGrant::validSession(session) || (role != "/agent" && role != "/viewer")) return std::nullopt;
    return RelayPath{std::string(session), role == "/agent"};
}

namespace {

struct Side {
    std::shared_ptr<WebSocket> socket;
    bool held = false;          // it has a message that the other side could not take
};
using SidePtr = std::shared_ptr<Side>;

struct Session {
    base::TimePoint until{};
    SidePtr sides[2];           // viewer, agent
    bool paired = false;
};

} // namespace

// The sockets' events hold this, so it outlives the relay for as long as one is on its way. They come on their servers'
// threads; sending, resuming and closing only queue something there, so all of it happens under the one lock.
struct Relay::Impl : std::enable_shared_from_this<Relay::Impl> {
    explicit Impl(Options o) : opt(std::move(o)) {}

    const Options opt;
    mutable std::mutex lock;
    std::map<std::string, Session> sessions;
    std::condition_variable stop;
    bool stopping = false;
    std::thread sweeper;

    int refusal(const RelayPath &p, const http::Request &r) const;   // 0 = it may join, else the HTTP status
    WebSocket::Events events(const RelayPath &p, const SidePtr &side);
    bool pass(const RelayPath &p, const SidePtr &side, const WebSocket::Message &m);
    void goOn(const RelayPath &p);
    void leave(const RelayPath &p, const SidePtr &side);
    void sweep();
    void sweepLoop();
    static void close(Session &s, const char *why);
    Side *other(const RelayPath &p) const;
};

int Relay::Impl::refusal(const RelayPath &p, const http::Request &r) const
{
    const std::string ticket = p.agent ? fleet::RelayTicket::agent(opt.reportToken, p.session) : fleet::RelayTicket::viewer(opt.viewerKey, p.session);
    if (!http::HttpServer::bearerMatches(r, ticket)) return 401;
    const auto it = sessions.find(p.session);
    if (it == sessions.end()) return 404;
    return it->second.sides[p.agent] ? 409 : 0;   // one viewer and one machine, never a second
}

Side *Relay::Impl::other(const RelayPath &p) const
{
    const auto it = sessions.find(p.session);
    return it == sessions.end() ? nullptr : it->second.sides[!p.agent].get();
}

WebSocket::Events Relay::Impl::events(const RelayPath &p, const SidePtr &side)
{
    WebSocket::Events e;
    const auto self = shared_from_this();
    e.opened = [self, p] { self->goOn(p); };   // the other side may have been waiting for this one
    e.message = [self, p, side](const WebSocket::Message &m) { return self->pass(p, side, m); };
    e.sent = [self, p](std::size_t queued) { if (queued < self->opt.maxQueued / 2) self->goOn(p); };
    e.closed = [self, p, side] { self->leave(p, side); };
    return e;
}

// To the other side; while that is missing or full, this one is not read.
bool Relay::Impl::pass(const RelayPath &p, const SidePtr &side, const WebSocket::Message &m)
{
    const std::lock_guard l(lock);
    Side *o = other(p);
    side->held = !o || !o->socket || o->socket->queued() > opt.maxQueued;
    if (!side->held) o->socket->send(m);
    return !side->held;
}

// `p` can take more: the other side reads on if it was held.
void Relay::Impl::goOn(const RelayPath &p)
{
    const std::lock_guard l(lock);
    Side *o = other(p);
    if (o && std::exchange(o->held, false) && o->socket) o->socket->resume();
}

// Once both sides have met, the session ends with the first to leave; before that a side may come back.
void Relay::Impl::leave(const RelayPath &p, const SidePtr &side)
{
    const std::lock_guard l(lock);
    const auto it = sessions.find(p.session);
    if (it == sessions.end() || it->second.sides[p.agent] != side) return;
    it->second.sides[p.agent].reset();
    if (!it->second.paired) return;
    close(it->second, "peer-gone");
    sessions.erase(it);
}

void Relay::Impl::close(Session &s, const char *why)
{
    for (const SidePtr &side : s.sides) if (side && side->socket) side->socket->close(why);
}

// Grants that ended take their sockets with them.
void Relay::Impl::sweep()
{
    const auto now = base::Time::now();
    std::erase_if(sessions, [now](auto &s) {
        if (s.second.until > now) return false;
        close(s.second, "expired");
        return true;
    });
}

void Relay::Impl::sweepLoop()
{
    std::unique_lock l(lock);
    while (!stop.wait_for(l, std::chrono::seconds(1), [this] { return stopping; })) sweep();
}

Relay::Relay(Options o) : d(std::make_shared<Impl>(std::move(o)))
{
    d->sweeper = std::thread([impl = d.get()] { impl->sweepLoop(); });
}

Relay::~Relay()
{
    {
        const std::lock_guard l(d->lock);
        d->stopping = true;
        for (auto &s : d->sessions) Impl::close(s.second, "disconnected");
        d->sessions.clear();
    }
    d->stop.notify_all();
    d->sweeper.join();
}

bool Relay::mayListen(const http::HttpServer::Options &o, std::string *err)
{
    const bool here = o.bindAddress.starts_with("127.") || o.bindAddress == "::1";
    if (!o.tlsCert.empty() || here) return true;
    *err = "without TLS the desktop relay only listens on this machine (127.0.0.1)";
    return false;
}

void Relay::serve(const http::ResponderPtr &s, const http::Request &r)
{
    const auto p = RelayPath::parse(r.path);
    const auto refuse = [&](int status) { s->sendJson(status, base::Json().set("ok", false).set("message", http::HttpServer::reasonPhrase(status))); };
    if (!p) return refuse(404);
    if (!http::Responder::isUpgrade(r)) return refuse(400);
    WebSocket::Options o;
    o.maxMessage = d->opt.maxMessage;
    o.idle = std::chrono::seconds(20);
    o.binary = true;
    const std::lock_guard l(d->lock);   // the events wait until the socket has its place
    if (const int status = d->refusal(*p, r); status != 0) return refuse(status);
    Session &session = d->sessions[p->session];
    const auto side = std::make_shared<Side>();
    side->socket = s->upgrade(r, o, d->events(*p, side));
    if (!side->socket) return s->abort();
    session.sides[p->agent] = side;
    session.paired = session.paired || session.sides[!p->agent];
}

bool Relay::hasRoomFor(const std::string &session) const
{
    const std::lock_guard l(d->lock);
    return fleet::DesktopGrant::validSession(session) && !d->sessions.contains(session) && d->sessions.size() < d->opt.maxSessions;
}

bool Relay::allow(const std::string &session, base::TimePoint until)
{
    if (!hasRoomFor(session)) return false;
    const std::lock_guard l(d->lock);
    d->sessions[session].until = until;
    return true;
}

bool Relay::has(const std::string &session) const
{
    const std::lock_guard l(d->lock);
    return d->sessions.contains(session);
}

void Relay::end(const std::string &session)
{
    const std::lock_guard l(d->lock);
    if (const auto it = d->sessions.find(session); it != d->sessions.end()) it->second.until = {};   // sweep() closes what has ended
}

std::size_t Relay::sessions() const
{
    const std::lock_guard l(d->lock);
    return d->sessions.size();
}

bool RelayServer::start(std::string *err)
{
    if (m_opt.reportToken.empty() || m_opt.viewerKey.empty()) { *err = "the desktop relay needs a report token"; return false; }
    http::HttpServer::Options o;
    o.bindAddress = m_opt.bindAddress;
    o.port = m_opt.port;
    o.tlsCert = m_opt.tlsCert;
    o.tlsKey = m_opt.tlsKey;
    o.maxRequest = 8 * 1024;
    if (!Relay::mayListen(o, err)) return false;
    m_http = std::make_unique<http::HttpServer>(o, [&relay = m_relay](const http::ResponderPtr &s, const http::Request &r) { relay.serve(s, r); });
    if (m_http->start(err)) return true;
    *err = "the desktop relay: " + *err;
    m_http.reset();
    return false;
}

} // namespace updraft::desk_relay
