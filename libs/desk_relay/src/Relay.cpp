#include "updraft/desk_relay/Relay.h"

#include "AnswerTo.h"
#include "HttpSide.h"
#include "Leftover.h"
#include "Session.h"
#include "Side.h"
#include "SocketSide.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/desk_relay/RelayPath.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/RelayTicket.h"

#include <algorithm>
#include <condition_variable>
#include <cstdlib>
#include <map>
#include <mutex>
#include <utility>
#include <vector>

namespace updraft::desk_relay
{

using http::WebSocket;

using SidePtr = std::shared_ptr<Side>;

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
    // soon: somebody waits for less than the usual second
    bool stopping = false;
    bool soon = false;
    int lines = 0; // that were ever offered
    base::ThreadHandle sweeper;

    bool offers(live::Transport t) const
    {
        return opt.offers.empty() || std::ranges::find(opt.offers, t) != opt.offers.end();
    }

    bool admits(const RelayPath& p, const http::Request& r) const;
    int refusal(const RelayPath& p, const std::string& link) const; // 0 = it may join, else the HTTP status
    void socket(const http::ResponderPtr& s, const http::Request& r, const RelayPath& p);
    void exchange(const Exchange& e, const http::ResponderPtr& s, const RelayPath& p);
    void join(const http::ResponderPtr& s, const http::Request& upgrade, Join j, const RelayPath& p);
    // after anything a client without a plain WebSocket said
    void settle(const RelayPath& p, const std::shared_ptr<HttpSide>& side);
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

// One viewer and one machine, never a second. The same client again takes its own place: its attempt before this one
// failed.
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
    WebSocket::Events events;
    const auto self = shared_from_this();

    events.opened = [self, p]
    {
        const std::lock_guard guard(self->lock);

        self->goOn(p);
    }; // the other side may have been waiting for this one

    events.message = [self, p, side](const Message& m)
    {
        return self->heard(p, side, m);
    };

    events.sent = [self, p](std::size_t queued)
    {
        if (queued < self->opt.maxQueued / 2)
        {
            const std::lock_guard guard(self->lock);

            self->goOn(p);
        }
    };

    events.closed = [self, p, side]
    {
        const std::lock_guard guard(self->lock);

        self->leave(p, side.get());
    };

    return events;
}

bool Relay::Impl::heard(const RelayPath& p, const std::shared_ptr<SocketSide>& side, const Message& m)
{
    const std::lock_guard guard(lock);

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
    Side* otherSide = other(p);

    side.held = !otherSide || !otherSide->ready() || otherSide->queued() > opt.maxQueued;

    if (!side.held)
    {
        otherSide->send(m);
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

    const SidePtr& me = it->second.sides[p.agent];
    const SidePtr side = it->second.sides[!p.agent];

    if (!me || !side || !me->ready())
    {
        return;
    }

    it->second.paired = it->second.paired || side->ready();

    if (me->queued() < opt.maxQueued && std::exchange(side->held, false))
    {
        side->resume();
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

    const auto hasEnded = [&](auto& entry)
    {
        if (entry.second.until > now)
        {
            return false;
        }

        close(entry.first, entry.second, "expired");
        return true;
    };

    std::erase_if(sessions, hasEnded);

    std::vector<std::pair<RelayPath, SidePtr>> all;

    for (const auto& [id, session] : sessions)
    {
        for (const bool agent : { false, true })
        {
            all.push_back({ { id, agent }, session.sides[agent] });
        }
    }

    const auto isEmpty = [](const auto& entry)
    {
        return !entry.second;
    };

    std::erase_if(all, isEmpty);
    soon = false;

    for (const auto& [path, side] : all)
    {
        side->tick(tick);

        if (const auto* http = dynamic_cast<const HttpSide*>(side.get()))
        {
            soon = soon || http->dueSoon();
        }

        if (side->left(tick))
        {
            leave(path, side.get());
        }
    }

    const auto isOver = [&](const Leftover& leftover)
    {
        return leftover.until < tick;
    };

    std::erase_if(leftovers, isOver);
}

void Relay::Impl::sweepLoop()
{
    std::unique_lock guard(lock);
    while (!stopping)
    {
        stop.wait_for(guard, std::chrono::milliseconds(soon ? 100 : 1000));

        if (!stopping)
        {
            sweep();
        }
    }
}

Relay::Relay(Options o)
    : d(std::make_shared<Impl>(std::move(o)))
{
    const auto runSweeper = [impl = d.get()]
    {
        impl->sweepLoop();
    };

    d->sweeper.start(runSweeper);
}

Relay::~Relay()
{
    {
        const std::lock_guard guard(d->lock);

        d->stopping = true;

        for (auto& s : d->sessions)
        {
            d->close(s.first, s.second, "disconnected");
        }

        d->sessions.clear();
        d->leftovers.clear();
    }

    d->stop.notify_all();
    d->sweeper.wait();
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

}

void Relay::serve(const http::ResponderPtr& s, const http::Request& r)
{
    const auto path = RelayPath::parse(r.path);

    if (!path)
    {
        return refuse(s, 404);
    }

    if (!http::Responder::isUpgrade(r) && r.method != "POST")
    {
        return refuse(s, 400);
    }

    if (!d->admits(*path, r))
    {
        return refuse(s, 401);
    }

    if (http::Responder::isUpgrade(r))
    {
        d->socket(s, r, *path);
    }
    else
    {
        d->request(s, r, *path);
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

    WebSocket::Options options;
    options.maxMessage = opt.maxMessage;
    options.idle = std::chrono::seconds(20);
    options.binary = true;

    if (!link.empty())
    {
        options.headers =
        {
            {
                live::Parcel::kLink,
                link
            }
        }; // so the client knows that a first word follows
    }

    const std::lock_guard guard(lock); // the events wait until the socket has its place

    if (const int status = refusal(p, link); status != 0)
    {
        return refuse(s, status);
    }

    const auto side = std::make_shared<SocketSide>(link);
    side->socket = s->upgrade(r, options, events(p, side));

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

    const std::lock_guard guard(lock);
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

    settle(p, side);
}

// Its messages first. What the other side does not take while this waits is not confirmed, and comes again with the
// next.
void Relay::Impl::exchange(const Exchange& e, const http::ResponderPtr& s, const RelayPath& p)
{
    if (!offers(live::Transport::Poll))
    {
        return refuse(s, 406);
    }

    const std::lock_guard guard(lock);
    int status = 404;
    const auto side = httpSide(p, e.link, e.parcel, &status);

    if (!side)
    {
        return refuse(s, status);
    }

    const bool bye = !e.parcel.over.empty();
    const auto ignoreAnswer = [](int, const std::string&) {};

    side->take(bye ? s : std::make_shared<http::Responder>(std::make_shared<AnswerTo>(ignoreAnswer)), e.parcel);

    if (!bye)
    {
        side->give(s, e.parcel, false,
                   std::clamp<std::chrono::milliseconds>(e.hold, std::chrono::milliseconds(0), HttpSide::kHold));
    }

    settle(p, side);

    if (side->dueSoon() && !std::exchange(soon, true))
    {
        stop.notify_all();
    }
}

void Relay::exchange(Exchange e)
{
    const auto responder = std::make_shared<http::Responder>(std::make_shared<AnswerTo>(e.done));
    const RelayPath path{ e.session, true };

    if (!fleet::DesktopGrant::validSession(e.session))
    {
        return refuse(responder, 404);
    }

    if (!live::Parcel::validLink(e.link) || !e.parcel.carries)
    {
        return refuse(responder, 400);
    }

    http::Request request;
    request.headers["authorization"] = "Bearer " + e.ticket;

    if (!d->admits(path, request))
    {
        return refuse(responder, 401);
    }

    d->exchange(e, responder, path);
}

void Relay::Impl::settle(const RelayPath& p, const std::shared_ptr<HttpSide>& side)
{
    if (side->queued() < opt.maxQueued / 2)
    {
        goOn(p);
    }

    if (side->left(Clock::now()))
    {
        leave(p, side.get());
    }
}

void Relay::Impl::join(const http::ResponderPtr& s, const http::Request& upgrade, Join j, const RelayPath& p)
{
    if (!offers(live::Transport::WebSocket))
    {
        return refuse(s, 426);
    }

    const std::lock_guard guard(lock);
    int status = 404;
    const auto side = httpSide(p, j.link, {}, &status);

    if (!side)
    {
        return refuse(s, status);
    }

    WebSocket::Options options;
    options.maxMessage = opt.maxMessage + live::Parcel::kBatch;
    options.idle = std::chrono::seconds(20);
    options.binary = true;

    options.headers =
    {
        {
            live::Parcel::kLink,
            j.link
        }
    };

    const auto self = shared_from_this();
    const int id = ++lines;
    WebSocket::Events events;

    events.message = [self, p, side, id](const Message& m)
    {
        const std::lock_guard inner(self->lock);

        side->heard(id, m);
        self->settle(p, side);
        return true;
    };

    events.closed = [self, side, id] // the session goes on with requests
    {
        const std::lock_guard inner(self->lock);

        side->lost(id);
    };

    if (auto socket = s->upgrade(upgrade, options, std::move(events)))
    {
        side->offer(std::move(socket), std::move(j.proof), id);
    }
    else
    {
        s->abort();
    }
}

void Relay::join(const http::ResponderPtr& s, const http::Request& upgrade, Join j)
{
    const RelayPath path{ j.session, true };
    http::Request request;
    request.headers["authorization"] = "Bearer " + j.ticket;

    if (!fleet::DesktopGrant::validSession(j.session) || !live::Parcel::validLink(j.link))
    {
        return refuse(s, 400);
    }

    if (!d->admits(path, request))
    {
        return refuse(s, 401);
    }

    d->join(s, upgrade, std::move(j), path);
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

    auto passMessage = [self, p, me](const Message& m)
    {
        const auto held = self.lock();

        return held && *me && held->pass(p, **me, m);
    };

    auto side = std::make_shared<HttpSide>(link, opt.silence, std::move(passMessage));
    *me = side.get();

    seat(p, side);
    return side;
}

bool Relay::hasRoomFor(const std::string& session) const
{
    const std::lock_guard guard(d->lock);

    return fleet::DesktopGrant::validSession(session) && !d->sessions.contains(session) &&
           d->sessions.size() < d->opt.maxSessions;
}

bool Relay::allow(const std::string& session, base::TimePoint until)
{
    if (!hasRoomFor(session))
    {
        return false;
    }

    const std::lock_guard guard(d->lock);

    d->sessions[session].until = until;
    return true;
}

bool Relay::has(const std::string& session) const
{
    const std::lock_guard guard(d->lock);

    return d->sessions.contains(session);
}

void Relay::end(const std::string& session)
{
    const std::lock_guard guard(d->lock);

    if (const auto it = d->sessions.find(session); it != d->sessions.end())
    {
        it->second.until = {}; // sweep() closes what has ended
    }
}

std::size_t Relay::sessions() const
{
    const std::lock_guard guard(d->lock);

    return d->sessions.size();
}

} // namespace updraft::desk_relay
