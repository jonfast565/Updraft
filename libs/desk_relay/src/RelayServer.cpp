#include "updraft/desk_relay/RelayServer.h"

#include "Side.h"
#include "updraft/fleet/DesktopGrant.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <utility>
#include <map>
#include <mutex>
#include <thread>
#include <vector>

namespace updraft::desk_relay
{

using http::WebSocket;

std::optional<RelayPath> RelayPath::parse(std::string_view target)
{
    static constexpr std::string_view kMark = "/v1/desk/";
    const std::size_t at = target.rfind(kMark);

    if (at == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view rest = target.substr(at + kMark.size());
    const std::string_view session = rest.substr(0, 32), role = rest.substr(session.size());

    if (!fleet::DesktopGrant::validSession(session) || (role != "/agent" && role != "/viewer"))
    {
        return std::nullopt;
    }

    return RelayPath{ std::string(session), role == "/agent" };
}

namespace
{

using SidePtr = std::shared_ptr<Side>;

struct Session
{
    base::TimePoint until{};
    SidePtr sides[2];       // viewer, agent
    std::string goodbye[2]; // the client that left last: a request of it that comes late does not take the place again
    bool paired = false;
};

// A side whose session ended and that has not asked for the last messages yet.
struct Leftover
{
    std::string session;
    std::shared_ptr<HttpSide> side;
    Clock::time_point until{};
};

} // namespace

// The sockets' events hold this, so it outlives the relay for as long as one is on its way. They come on their servers'
// threads; sending, resuming and closing only queue something there, so all of it happens under the one lock.
struct Relay::Impl : std::enable_shared_from_this<Relay::Impl>
{
    explicit Impl(Options o)
        : opt(std::move(o))
    {}

    const Options opt;
    mutable std::mutex lock;
    std::map<std::string, Session> sessions;
    std::vector<Leftover> leftovers;
    std::condition_variable stop;
    bool stopping = false, soon = false; // soon: somebody waits for less than the usual second
    std::thread sweeper;

    bool offers(live::Transport t) const
    {
        return opt.offers.empty() || std::find(opt.offers.begin(), opt.offers.end(), t) != opt.offers.end();
    }

    bool admits(const RelayPath& p, const http::Request& r) const;
    int refusal(const RelayPath& p, const std::string& link) const; // 0 = it may join, else the HTTP status
    void socket(const http::ResponderPtr& s, const http::Request& r, const RelayPath& p);
    void exchange(const Exchange& e, const http::ResponderPtr& s, const RelayPath& p);
    void request(const http::ResponderPtr& s, const http::Request& r, const RelayPath& p);
    std::shared_ptr<HttpSide> httpSide(const RelayPath& p, const std::string& link, const live::Parcel& first,
                                       int* status);
    WebSocket::Events events(const RelayPath& p, const std::shared_ptr<SocketSide>& side);
    bool heard(const RelayPath& p, const std::shared_ptr<SocketSide>& side, const Message& m);
    // Under the lock:
    bool pass(const RelayPath& p, Side& side, const Message& m);
    void goOn(const RelayPath& p);
    void seat(const RelayPath& p, const SidePtr& side);
    void leave(const RelayPath& p, const Side* side);
    void sweep();
    void sweepLoop();
    void close(const std::string& id, Session& s, const char* why);
    Side* other(const RelayPath& p) const;
};

bool Relay::Impl::admits(const RelayPath& p, const http::Request& r) const
{
    return http::HttpServer::bearerMatches(r, p.agent ? fleet::RelayTicket::agent(opt.agentKey, p.session)
                                                      : fleet::RelayTicket::viewer(opt.viewerKey, p.session));
}

// One viewer and one machine, never a second. The same client again takes its own place: its attempt before this one failed.
int Relay::Impl::refusal(const RelayPath& p, const std::string& link) const
{
    const auto it = sessions.find(p.session);

    if (it == sessions.end())
    {
        return 404;
    }

    const SidePtr& there = it->second.sides[p.agent];
    return there && (link.empty() || there->link != link) ? 409 : 0;
}

Side* Relay::Impl::other(const RelayPath& p) const
{
    const auto it = sessions.find(p.session);
    return it == sessions.end() ? nullptr : it->second.sides[!p.agent].get();
}

WebSocket::Events Relay::Impl::events(const RelayPath& p, const std::shared_ptr<SocketSide>& side)
{
    WebSocket::Events e;
    const auto self = shared_from_this();
    e.opened = [self, p]
    {
        const std::lock_guard l(self->lock);
        self->goOn(p);
    }; // the other side may have been waiting for this one

    e.message = [self, p, side](const Message& m)
    {
        return self->heard(p, side, m);
    };

    e.sent = [self, p](std::size_t queued)
    {
        if (queued < self->opt.maxQueued / 2)
        {
            const std::lock_guard l(self->lock);
            self->goOn(p);
        }
    };

    e.closed = [self, p, side]
    {
        const std::lock_guard l(self->lock);
        self->leave(p, side.get());
    };

    return e;
}

bool Relay::Impl::heard(const RelayPath& p, const std::shared_ptr<SocketSide>& side, const Message& m)
{
    const std::lock_guard l(lock);

    if (!side->link.empty() && !side->heard)
    {
        side->heard = true;

        for (const Message& left : std::exchange(side->backlog, {}))
        {
            side->send(left);
        }

        goOn(p);

        if (m->empty())
        {
            return true;
        }
    }

    return pass(p, *side, m);
}

// To the other side; while that is missing or full, this one is not read.
bool Relay::Impl::pass(const RelayPath& p, Side& side, const Message& m)
{
    Side* o = other(p);
    side.held = !o || !o->ready() || o->queued() > opt.maxQueued;

    if (!side.held)
    {
        o->send(m);
    }

    return !side.held;
}

// `p` can take more: the other side reads on if it was held.
void Relay::Impl::goOn(const RelayPath& p)
{
    const auto it = sessions.find(p.session);

    if (it == sessions.end())
    {
        return;
    }

    const SidePtr &me = it->second.sides[p.agent], o = it->second.sides[!p.agent];

    if (!me || !o || !me->ready())
    {
        return;
    }

    it->second.paired = it->second.paired || o->ready();

    if (me->queued() < opt.maxQueued && std::exchange(o->held, false))
    {
        o->resume();
    }
}

void Relay::Impl::seat(const RelayPath& p, const SidePtr& side)
{
    const SidePtr before = std::exchange(sessions[p.session].sides[p.agent], side);
    if (before)
    {
        before->close("replaced");
    }

    goOn(p);
}

// Once both sides have met, the session ends with the first to leave; before that a side may come back.
void Relay::Impl::leave(const RelayPath& p, const Side* side)
{
    const auto it = sessions.find(p.session);

    if (it == sessions.end() || it->second.sides[p.agent].get() != side)
    {
        return;
    }

    const SidePtr gone = std::exchange(it->second.sides[p.agent], nullptr);
    if (gone->saidGoodbye())
    {
        it->second.goodbye[p.agent] = gone->link;
    }

    if (!it->second.paired)
    {
        return;
    }

    close(p.session, it->second, "peer-gone");
    sessions.erase(it);
}

void Relay::Impl::close(const std::string& id, Session& s, const char* why)
{
    for (const SidePtr& side : s.sides)
    {
        if (!side)
        {
            continue;
        }

        side->close(why);

        if (side->delivered())
        {
            continue;
        }

        leftovers.push_back(
        {
            id, std::static_pointer_cast<HttpSide>(side), Clock::now() + std::chrono::seconds(10)
        }); // a socket has nothing to hand over
    }
}

// Grants that ended take their sides with them, and so does a side that is gone.
void Relay::Impl::sweep()
{
    const auto now = base::Time::now();
    const auto tick = Clock::now();
    std::erase_if(sessions,
                  [&](auto& s)
                  {
                      if (s.second.until > now)
                      {
                          return false;
                      }

                      close(s.first, s.second, "expired");
                      return true;
                  });
    std::vector<std::pair<RelayPath, SidePtr>> all;

    for (const auto& [id, s] : sessions)
    {
        for (const bool agent : { false, true })
        {
            if (s.sides[agent])
            {
                all.push_back({ { id, agent }, s.sides[agent] });
            }
        }
    }

    soon = false;

    for (const auto& [p, side] : all)
    {
        side->tick(tick);

        if (const auto* http = dynamic_cast<const HttpSide*>(side.get()))
        {
            soon = soon || http->dueSoon();
        }

        if (side->left(tick))
        {
            leave(p, side.get());
        }
    }

    std::erase_if(leftovers,
                  [&](const Leftover& l)
                  {
                      return l.until < tick;
                  });
}

void Relay::Impl::sweepLoop()
{
    std::unique_lock l(lock);
    while (!stopping)
    {
        stop.wait_for(l, std::chrono::milliseconds(soon ? 100 : 1000));

        if (!stopping)
        {
            sweep();
        }
    }
}

Relay::Relay(Options o)
    : d(std::make_shared<Impl>(std::move(o)))
{
    d->sweeper = std::thread(
        [impl = d.get()]
        {
            impl->sweepLoop();
        });
}

Relay::~Relay()
{
    {
        const std::lock_guard l(d->lock);
        d->stopping = true;

        for (auto& s : d->sessions)
        {
            d->close(s.first, s.second, "disconnected");
        }

        d->sessions.clear();
        d->leftovers.clear();
    }

    d->stop.notify_all();
    d->sweeper.join();
}

bool Relay::mayListen(const http::HttpServer::Options& o, std::string* err)
{
    const bool here = o.bindAddress.starts_with("127.") || o.bindAddress == "::1";
    if (!o.tlsCert.empty() || here)
    {
        return true;
    }

    *err = "without TLS the desktop relay only listens on this machine (127.0.0.1)";
    return false;
}

namespace
{

void refuse(const http::ResponderPtr& s, int status)
{
    s->sendJson(status, base::Json().set("ok", false).set("message", http::HttpServer::reasonPhrase(status)));
}

} // namespace

void Relay::serve(const http::ResponderPtr& s, const http::Request& r)
{
    const auto p = RelayPath::parse(r.path);

    if (!p)
    {
        return refuse(s, 404);
    }

    if (!http::Responder::isUpgrade(r) && r.method != "POST")
    {
        return refuse(s, 400);
    }

    if (!d->admits(*p, r))
    {
        return refuse(s, 401);
    }

    if (http::Responder::isUpgrade(r))
    {
        d->socket(s, r, *p);
    }
    else
    {
        d->request(s, r, *p);
    }
}

void Relay::Impl::socket(const http::ResponderPtr& s, const http::Request& r, const RelayPath& p)
{
    if (!offers(live::Transport::WebSocket))
    {
        return refuse(s, 426);
    }

    const std::string link = r.header("x-updraft-link");

    if (!link.empty() && !live::Parcel::validLink(link))
    {
        return refuse(s, 400);
    }

    WebSocket::Options o;
    o.maxMessage = opt.maxMessage;
    o.idle = std::chrono::seconds(20);
    o.binary = true;

    if (!link.empty())
    {
        o.headers =
        {
            {
                live::Parcel::kLink,
                link
            }
        }; // so the client knows that a first word follows
    }

    const std::lock_guard l(lock); // the events wait until the socket has its place

    if (const int status = refusal(p, link); status != 0)
    {
        return refuse(s, status);
    }

    const auto side = std::make_shared<SocketSide>(link);
    side->socket = s->upgrade(r, o, events(p, side));

    if (!side->socket)
    {
        return s->abort();
    }

    if (!link.empty())
    {
        side->socket->send(std::make_shared<const std::string>());
    }

    if (const SidePtr before = sessions[p.session].sides[p.agent])
    {
        side->backlog = before->unconfirmed();
    }

    seat(p, side);
}

void Relay::Impl::request(const http::ResponderPtr& s, const http::Request& r, const RelayPath& p)
{
    const std::string link = r.header("x-updraft-link");
    auto parcel = live::Parcel::parse(r.body);

    if (!parcel || !live::Parcel::validLink(link))
    {
        return refuse(s, 400);
    }

    const bool stream = r.header("accept").find("text/event-stream") != std::string::npos;

    if (!offers(stream ? live::Transport::Events : live::Transport::Poll) && !parcel->carries)
    {
        return refuse(s, 406);
    }

    const std::lock_guard l(lock);
    int status = 404;
    const auto side = httpSide(p, link, *parcel, &status);

    if (!side)
    {
        return refuse(s, status);
    }

    if (parcel->carries)
    {
        side->take(s, std::move(*parcel));
    }
    else
    {
        side->give(s, *parcel, stream);
    }

    if (side->queued() < opt.maxQueued / 2)
    {
        goOn(p);
    }

    if (side->left(Clock::now()))
    {
        leave(p, side.get());
    }
}

// The answer to somebody who did not come with an HTTP request of their own.
class AnswerTo final : public http::Responder::Connection
{
public:
    using Done = std::function<void(int, const std::string&)>;

    explicit AnswerTo(Done done)
        : m_done(std::move(done))
    {}

    ~AnswerTo() override { tell(503, {}); }

    void write(std::string bytes) override
    {
        const std::size_t code = bytes.find(' '), body = bytes.find("\r\n\r\n");
        const bool whole = code != std::string::npos && body != std::string::npos;
        tell(whole ? std::atoi(bytes.c_str() + code) : 500, whole ? bytes.substr(body + 4) : std::string());
    }

    void abort() override { tell(503, {}); }

    bool open() const override { return m_done != nullptr; }

private:
    void tell(int status, const std::string& body)
    {
        if (const Done done = std::exchange(m_done, nullptr))
        {
            done(status, body);
        }
    }

    Done m_done;
};

// Its messages first. What the other side does not take while this waits is not confirmed, and comes again with the next.
void Relay::Impl::exchange(const Exchange& e, const http::ResponderPtr& s, const RelayPath& p)
{
    if (!offers(live::Transport::Poll))
    {
        return refuse(s, 406);
    }

    const std::lock_guard l(lock);
    int status = 404;
    const auto side = httpSide(p, e.link, e.parcel, &status);

    if (!side)
    {
        return refuse(s, status);
    }

    const bool bye = !e.parcel.over.empty();
    side->take(bye ? s : std::make_shared<http::Responder>(std::make_shared<AnswerTo>([](int, const std::string&) {})),
               e.parcel);

    if (!bye)
    {
        side->give(s, e.parcel, false,
                   std::clamp<std::chrono::milliseconds>(e.hold, std::chrono::milliseconds(0), HttpSide::kHold));
    }

    if (side->queued() < opt.maxQueued / 2)
    {
        goOn(p);
    }

    if (side->left(Clock::now()))
    {
        leave(p, side.get());
    }

    if (side->dueSoon() && !std::exchange(soon, true))
    {
        stop.notify_all();
    }
}

void Relay::exchange(Exchange e)
{
    const auto s = std::make_shared<http::Responder>(std::make_shared<AnswerTo>(e.done));
    const RelayPath p{ e.session, true };

    if (!fleet::DesktopGrant::validSession(e.session))
    {
        return refuse(s, 404);
    }

    if (!live::Parcel::validLink(e.link) || !e.parcel.carries)
    {
        return refuse(s, 400);
    }

    http::Request r;
    r.headers["authorization"] = "Bearer " + e.ticket;

    if (!d->admits(p, r))
    {
        return refuse(s, 401);
    }

    d->exchange(e, s, p);
}

// The place this client has, or a new one when its first request comes.
std::shared_ptr<HttpSide> Relay::Impl::httpSide(const RelayPath& p, const std::string& link, const live::Parcel& first,
                                                int* status)
{
    for (const Leftover& l : leftovers)
    {
        if (l.session == p.session && l.side->link == link)
        {
            return l.side;
        }
    }

    *status = refusal(p, link);

    if (*status != 0)
    {
        return nullptr;
    }

    const SidePtr there = sessions[p.session].sides[p.agent];
    if (auto same = std::dynamic_pointer_cast<HttpSide>(there))
    {
        return same;
    }

    *status = 404;

    if (link == sessions[p.session].goodbye[p.agent])
    {
        return nullptr;
    }

    if (first.from != 0 || first.ack != 0)
    {
        return nullptr; // it lost its place, and with it what was under way
    }

    const auto self = weak_from_this();
    const auto me = std::make_shared<Side*>(nullptr);
    auto side = std::make_shared<HttpSide>(link, opt.silence,
                                           [self, p, me](const Message& m)
                                           {
                                               const auto d = self.lock();
                                               return d && *me && d->pass(p, **me, m);
                                           });
    *me = side.get();
    seat(p, side);
    return side;
}

bool Relay::hasRoomFor(const std::string& session) const
{
    const std::lock_guard l(d->lock);
    return fleet::DesktopGrant::validSession(session) && !d->sessions.contains(session) &&
           d->sessions.size() < d->opt.maxSessions;
}

bool Relay::allow(const std::string& session, base::TimePoint until)
{
    if (!hasRoomFor(session))
    {
        return false;
    }

    const std::lock_guard l(d->lock);
    d->sessions[session].until = until;
    return true;
}

bool Relay::has(const std::string& session) const
{
    const std::lock_guard l(d->lock);
    return d->sessions.contains(session);
}

void Relay::end(const std::string& session)
{
    const std::lock_guard l(d->lock);

    if (const auto it = d->sessions.find(session); it != d->sessions.end())
    {
        it->second.until = {}; // sweep() closes what has ended
    }
}

std::size_t Relay::sessions() const
{
    const std::lock_guard l(d->lock);
    return d->sessions.size();
}

bool RelayServer::start(std::string* err)
{
    if (m_opt.agentKey.empty() || m_opt.viewerKey.empty())
    {
        *err = "the relay needs a key for each side";
        return false;
    }

    http::HttpServer::Options o;
    o.bindAddress = m_opt.bindAddress;
    o.port = m_opt.port;
    o.tlsCert = m_opt.tlsCert;
    o.tlsKey = m_opt.tlsKey;
    o.maxRequest = live::Parcel::kMaxText + 16 * 1024;

    if (!Relay::mayListen(o, err))
    {
        return false;
    }

    m_http = std::make_unique<http::HttpServer>(o,
                                                [&relay = m_relay](const http::ResponderPtr& s, const http::Request& r)
                                                {
                                                    relay.serve(s, r);
                                                });

    if (m_http->start(err))
    {
        return true;
    }

    *err = "the desktop relay: " + *err;
    m_http.reset();
    return false;
}

} // namespace updraft::desk_relay
