#include "updraft/live_server/Hub.h"

#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
#include <thread>
#include <utility>

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::live
{

using base::Json;
using Clock = std::chrono::steady_clock;
using std::chrono::milliseconds;

namespace
{

constexpr std::size_t kMostQueued = 256 * 1024; // a client that takes nothing any more is let go

struct Line
{
    Hub::Who who;
    Transport transport = Transport::Poll;
    std::shared_ptr<http::WebSocket> socket;
    std::shared_ptr<http::Stream> stream;
    http::ResponderPtr answer;          // a poll's
    std::shared_ptr<const Hello> hello; // null: a WebSocket that has not said it yet
    Topics told;
    std::string key;
    bool due = false, greeted = false;
    Clock::time_point since = Clock::now(), last{}, beat = Clock::now();

    bool open() const { return socket ? socket->open() : stream ? stream->open() : answer && answer->connected(); }

    std::size_t queued() const { return socket ? socket->queued() : stream ? stream->queued() : 0; }

    void say(const News& n)
    {
        beat = last = Clock::now();

        const std::string text = n.dump();
        if (socket)
        {
            socket->send(std::make_shared<const std::string>(text));
        }
        else if (stream)
        {
            stream->send(EventReader::event(text));
        }
        else
        {
            answer->send(200, text, { { "Content-Type", "application/json" }, { "Cache-Control", "no-store" } });
        }
    }

    void end(const std::string& why)
    {
        if (socket)
        {
            socket->close(why);
        }
        else if (stream)
        {
            stream->close();
        }
        else if (answer->connected())
        {
            answer->sendJson(200, Json().set("topics", Json::Object{}).set("over", why));
        }
    }
};

} // namespace

struct Hub::Impl : std::enable_shared_from_this<Hub::Impl>
{
    Impl(Options o, Hooks h)
        : opt(std::move(o)),
          hooks(std::move(h))
    {}

    const Options opt;
    const Hooks hooks;
    mutable std::mutex lock;
    std::condition_variable wake;
    std::map<std::uint64_t, Line> lines;
    std::map<std::pair<std::string, std::string>, std::uint64_t> byKey;
    std::uint64_t next = 1;
    bool stopping = false, look = false;
    std::thread thread;

    bool offers(Transport t) const { return std::find(opt.offers.begin(), opt.offers.end(), t) != opt.offers.end(); }

    std::uint64_t add(Line l);
    void remove(std::uint64_t id);
    void erase(std::map<std::uint64_t, Line>::iterator it);
    void hello(std::uint64_t id, const std::string& text);
    void run();
    Clock::time_point upkeep();
    void tell(std::uint64_t id, int nth);
    void take(Line& l, std::uint64_t id, const std::string& key);
    void acceptSocket(const http::ResponderPtr& s, const http::Request& r, Line l);
    void acceptRequest(const http::ResponderPtr& s, const http::Request& r, Line l);
};

std::size_t Hub::room()
{
    constexpr std::size_t kMost = 5000;

#ifndef _WIN32
    rlimit files{};
    if (getrlimit(RLIMIT_NOFILE, &files) == 0 && files.rlim_cur != RLIM_INFINITY)
    {
        return std::min<std::size_t>(kMost, std::size_t(files.rlim_cur) / 2);
    }
#endif

    return kMost;
}

Hub::Hub(Options options, Hooks hooks)
    : d(std::make_shared<Impl>(std::move(options), std::move(hooks)))
{
    d->thread = std::thread(
        [impl = d.get()]
        {
            impl->run();
        });
}

Hub::~Hub()
{
    {
        const std::lock_guard l(d->lock);
        d->stopping = true;
    }

    d->wake.notify_all();
    d->thread.join();
    const std::lock_guard l(d->lock);

    for (auto& [id, line] : d->lines)
    {
        line.end("stopping");
    }

    d->lines.clear();
}

void Hub::serve(const http::ResponderPtr& s, const http::Request& r, Who who)
{
    const auto refuse = [&s](int status, const char* why)
    {
        s->sendJson(status, Json().set("ok", false).set("message", why));
    };

    Line l;
    l.who = std::move(who);
    const bool upgrade = http::Responder::isUpgrade(r);

    if (!upgrade && r.method != "POST")
    {
        return refuse(r.method == "GET" ? 426 : 405, "use POST, or a WebSocket");
    }

    if (!upgrade && r.body.size() > Hello::kMaxBytes)
    {
        return refuse(413, "too long");
    }

    l.transport = upgrade                                                             ? Transport::WebSocket
                  : r.header("accept").find("text/event-stream") != std::string::npos ? Transport::Events
                                                                                      : Transport::Poll;

    if (!d->offers(l.transport))
    {
        return refuse(406, "this server does not offer that transport");
    }

    if (upgrade)
    {
        return d->acceptSocket(s, r, std::move(l));
    }

    std::string why;
    const auto hello = Hello::parse(r.body, &why);

    if (!hello)
    {
        return refuse(400, why.c_str());
    }

    l.hello = std::make_shared<const Hello>(*hello);
    l.told = hello->topics;
    l.due = true;
    d->acceptRequest(s, r, std::move(l));
}

// Its events come on the server's connection thread and only leave a note here.
void Hub::Impl::acceptSocket(const http::ResponderPtr& s, const http::Request& r, Line l)
{
    http::WebSocket::Options o;
    o.maxMessage = Hello::kMaxBytes;
    o.idle = std::chrono::seconds(60);
    const std::lock_guard g(lock);

    if (lines.size() >= opt.most)
    {
        return s->sendJson(503, Json().set("ok", false).set("message", "too many are connected"));
    }

    const std::uint64_t id = next++;
    http::WebSocket::Events e;
    const auto self = shared_from_this();
    e.message = [self, id](const http::WebSocket::Message& m)
    {
        self->hello(id, *m);
        return true;
    };

    e.closed = [self, id]
    {
        self->remove(id);
    };

    l.socket = s->upgrade(r, o, std::move(e));

    if (!l.socket)
    {
        return s->sendJson(426, Json().set("ok", false).set("message", "no WebSockets here"));
    }

    lines.emplace(id, std::move(l));
}

void Hub::Impl::acceptRequest(const http::ResponderPtr& s, const http::Request&, Line l)
{
    {
        const std::lock_guard g(lock);

        if (lines.size() >= opt.most)
        {
            return s->sendJson(503, Json().set("ok", false).set("message", "too many are connected"));
        }

        if (l.transport == Transport::Poll)
        {
            l.answer = s;
        }
        else
        {
            l.stream = s->stream(200,
            {
                { "Content-Type", "text/event-stream" },
                { "Cache-Control", "no-store, no-transform" },
                { "X-Accel-Buffering", "no" }
            });
        }

        if (!l.answer && !l.stream)
        {
            return s->sendJson(406, Json().set("ok", false).set("message", "no streams here"));
        }

        lines.emplace(next++, std::move(l));
        look = true;
    }

    wake.notify_all();
}

void Hub::Impl::hello(std::uint64_t id, const std::string& text)
{
    const auto h = Hello::parse(text);
    {
        const std::lock_guard g(lock);
        const auto it = lines.find(id);

        if (it == lines.end())
        {
            return;
        }

        if (!h)
        {
            return it->second.end("bad-hello");
        }

        it->second.hello = std::make_shared<const Hello>(*h);
        it->second.told = h->topics;
        it->second.due = look = true;
    }

    wake.notify_all();
}

void Hub::Impl::remove(std::uint64_t id)
{
    const std::lock_guard g(lock);

    if (const auto it = lines.find(id); it != lines.end())
    {
        erase(it);
    }
}

void Hub::Impl::erase(std::map<std::uint64_t, Line>::iterator it)
{
    const auto k = byKey.find({ it->second.who.kind, it->second.key });
    if (k != byKey.end() && k->second == it->first)
    {
        byKey.erase(k);
    }

    lines.erase(it);
}

void Hub::changed(const std::string& kind, const std::function<bool(const Hello&)>& whom)
{
    {
        const std::lock_guard g(d->lock);

        for (auto& [id, l] : d->lines)
        {
            if (l.who.kind != kind || !l.hello || (whom && !whom(*l.hello)))
            {
                continue;
            }

            l.due = d->look = true;
        }

        if (!d->look)
        {
            return;
        }
    }

    d->wake.notify_all();
}

void Hub::update(const std::string& kind, const std::string& key, const Json& fields)
{
    {
        const std::lock_guard g(d->lock);
        const auto it = d->byKey.find({ kind, key });

        if (it == d->byKey.end())
        {
            return;
        }

        Line& l = d->lines.at(it->second);
        Hello h = *l.hello;
        h.fields = fields;
        l.hello = std::make_shared<const Hello>(std::move(h));
        l.due = d->look = true;
    }

    d->wake.notify_all();
}

std::size_t Hub::count(const std::string& kind) const
{
    const std::lock_guard g(d->lock);
    return std::size_t(std::count_if(d->lines.begin(), d->lines.end(),
                                     [&](const auto& l)
                                     {
                                         return l.second.who.kind == kind && l.second.hello;
                                     }));
}

std::optional<Transport> Hub::transportOf(const std::string& kind, const std::string& key) const
{
    const std::lock_guard g(d->lock);
    const auto it = d->byKey.find({ kind, key });
    return it == d->byKey.end() ? std::nullopt : std::optional(d->lines.at(it->second).transport);
}

void Hub::Impl::run()
{
    std::unique_lock g(lock);
    while (!stopping)
    {
        const auto until = upkeep();
        std::vector<std::uint64_t> due;

        const auto now = Clock::now();
        for (const auto& [id, l] : lines)
        {
            if (l.due && l.last + l.who.apart <= now)
            {
                due.push_back(id);
            }
        }

        if (due.empty())
        {
            wake.wait_until(g, until,
                            [this]
                            {
                                return stopping || look;
                            });
            look = false;
            continue;
        }

        int nth = 0;
        for (const std::uint64_t id : due)
        {
            if (stopping)
            {
                return;
            }

            g.unlock();
            tell(id, nth++);
            g.lock();
        }
    }
}

// What time brings: signs of life, polls that waited long enough, clients that have gone. Returns when to look again.
Clock::time_point Hub::Impl::upkeep()
{
    const auto now = Clock::now();
    auto until = now + milliseconds(1000);
    until = std::min(until, now + std::min(opt.hold, opt.beat));

    for (auto it = lines.begin(); it != lines.end();)
    {
        const auto here = it++;
        Line& l = here->second;

        if (!l.open())
        {
            erase(here);
            continue;
        }

        if (l.queued() > kMostQueued || (!l.hello && now - l.since > opt.greeting))
        {
            l.end("slow");
            erase(here);
            continue;
        }

        if (l.answer && now - l.since >= opt.hold)
        {
            l.say({ {}, opt.offers, {}, {} });
            erase(here);
            continue;
        }

        if (l.stream && now - l.beat >= opt.beat)
        {
            l.stream->send(EventReader::beat());
            l.beat = now;
        }

        if (l.due)
        {
            until = std::min(until, l.last + l.who.apart);
        }
    }

    return until;
}

// Compares what the line was told with how things are, and tells it the difference.
void Hub::Impl::tell(std::uint64_t id, int nth)
{
    Who who;
    std::shared_ptr<const Hello> hello;

    {
        const std::lock_guard g(lock);
        const auto it = lines.find(id);

        if (it == lines.end())
        {
            return;
        }

        it->second.due = false; // what changes from here on makes it due again
        who = it->second.who;
        hello = it->second.hello;
    }

    const auto now = hooks.now(who, *hello);
    const std::lock_guard g(lock);
    const auto it = lines.find(id);

    if (it == lines.end())
    {
        return;
    }

    Line& l = it->second;

    if (!now)
    {
        l.end("ended");
        return erase(it);
    }

    take(l, id, now->key);
    News n;
    n.offers = opt.offers;

    for (const auto& [topic, version] : now->topics)
    {
        const auto told = l.told.find(topic);
        if (told == l.told.end() || told->second != version)
        {
            n.topics.emplace(topic, version);
        }

        l.told[topic] = version;
    }

    const bool first =
        !std::exchange(l.greeted, true) && !l.answer; // a stream or a WebSocket hears at once that it works
    if (n.topics.empty() && !first)
    {
        return;
    }

    if (!n.topics.empty())
    {
        n.after = std::min<milliseconds>(nth * who.spread, milliseconds(30000));
    }

    l.say(n);

    if (l.answer)
    {
        erase(it);
    }
}

// The newest line with a key has it. The one before is told why it ends, or two machines with one id would take turns.
void Hub::Impl::take(Line& l, std::uint64_t id, const std::string& key)
{
    if (key.empty() || l.key == key)
    {
        return;
    }

    l.key = key;
    auto& holder = byKey[{ l.who.kind, key }];
    const std::uint64_t before = std::exchange(holder, id);
    const auto old = lines.find(before);

    if (before == 0 || before == id || old == lines.end())
    {
        return;
    }

    if (!old->second.answer)
    {
        old->second.say({ {}, {}, {}, "replaced" });
    }

    old->second.end("replaced");
    lines.erase(old);
}

} // namespace updraft::live
