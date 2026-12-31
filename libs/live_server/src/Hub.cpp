#include "updraft/live_server/Hub.h"

#include "HubLine.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/live/EventReader.h"

#include <algorithm>
#include <condition_variable>
#include <map>
#include <mutex>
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

}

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
    std::map<std::uint64_t, HubLine> lines;
    std::map<std::pair<std::string, std::string>, std::uint64_t> byKey;
    std::uint64_t next = 1;
    bool stopping = false;
    bool look = false;
    base::ThreadHandle thread;

    bool offers(Transport t) const { return std::ranges::find(opt.offers, t) != opt.offers.end(); }

    std::uint64_t add(HubLine l);
    void remove(std::uint64_t id);
    void erase(std::map<std::uint64_t, HubLine>::iterator it);
    void hello(std::uint64_t id, const std::string& text);
    void run();
    std::vector<std::uint64_t> dueLines() const;
    void tellAll(const std::vector<std::uint64_t>& due, std::unique_lock<std::mutex>& guard); // unlocks for each
    Clock::time_point upkeep();
    void tell(std::uint64_t id, int nth);
    void take(HubLine& l, std::uint64_t id, const std::string& key);
    void acceptSocket(const http::ResponderPtr& s, const http::Request& r, HubLine l);
    void acceptRequest(const http::ResponderPtr& s, const http::Request& r, HubLine l);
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
    const auto serve = [impl = d.get()]
    {
        impl->run();
    };

    d->thread.start(serve);
}

Hub::~Hub()
{
    {
        const std::lock_guard guard(d->lock);

        d->stopping = true;
    }

    d->wake.notify_all();
    d->thread.wait();

    const std::lock_guard guard(d->lock);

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

    HubLine line;
    line.who = std::move(who);
    const bool upgrade = http::Responder::isUpgrade(r);

    if (!upgrade && r.method != "POST")
    {
        return refuse(r.method == "GET" ? 426 : 405, "use POST, or a WebSocket");
    }

    if (!upgrade && r.body.size() > Hello::kMaxBytes)
    {
        return refuse(413, "too long");
    }

    line.transport = upgrade                                                             ? Transport::WebSocket
                     : r.header("accept").find("text/event-stream") != std::string::npos ? Transport::Events
                                                                                         : Transport::Poll;

    if (!d->offers(line.transport))
    {
        return refuse(406, "this server does not offer that transport");
    }

    if (upgrade)
    {
        return d->acceptSocket(s, r, std::move(line));
    }

    std::string why;
    const auto hello = Hello::parse(r.body, &why);

    if (!hello)
    {
        return refuse(400, why.c_str());
    }

    line.hello = std::make_shared<const Hello>(*hello);
    line.told = hello->topics;
    line.due = true;
    d->acceptRequest(s, r, std::move(line));
}

// Its events come on the server's connection thread and only leave a note here.
void Hub::Impl::acceptSocket(const http::ResponderPtr& s, const http::Request& r, HubLine l)
{
    http::WebSocket::Options options;
    options.maxMessage = Hello::kMaxBytes;
    options.idle = std::chrono::seconds(60);
    const std::lock_guard guard(lock);

    if (lines.size() >= opt.most)
    {
        return s->sendJson(503, Json().set("ok", false).set("message", "too many are connected"));
    }

    const std::uint64_t id = next++;
    http::WebSocket::Events events;
    const auto self = shared_from_this();

    events.message = [self, id](const http::WebSocket::Message& m)
    {
        self->hello(id, *m);
        return true;
    };

    events.closed = [self, id]
    {
        self->remove(id);
    };

    l.socket = s->upgrade(r, options, std::move(events));

    if (!l.socket)
    {
        return s->sendJson(426, Json().set("ok", false).set("message", "no WebSockets here"));
    }

    lines.emplace(id, std::move(l));
}

void Hub::Impl::acceptRequest(const http::ResponderPtr& s, const http::Request&, HubLine l)
{
    {
        const std::lock_guard guard(lock);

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
    const auto hello = Hello::parse(text);
    {
        const std::lock_guard guard(lock);
        const auto it = lines.find(id);

        if (it == lines.end())
        {
            return;
        }

        if (!hello)
        {
            return it->second.end("bad-hello");
        }

        it->second.hello = std::make_shared<const Hello>(*hello);
        it->second.told = hello->topics;
        it->second.due = look = true;
    }

    wake.notify_all();
}

void Hub::Impl::remove(std::uint64_t id)
{
    const std::lock_guard guard(lock);

    if (const auto it = lines.find(id); it != lines.end())
    {
        erase(it);
    }
}

void Hub::Impl::erase(std::map<std::uint64_t, HubLine>::iterator it)
{
    const auto found = byKey.find({ it->second.who.kind, it->second.key });
    if (found != byKey.end() && found->second == it->first)
    {
        byKey.erase(found);
    }

    lines.erase(it);
}

void Hub::changed(const std::string& kind, const std::function<bool(const Hello&)>& whom)
{
    {
        const std::lock_guard guard(d->lock);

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
        const std::lock_guard guard(d->lock);
        const auto it = d->byKey.find({ kind, key });

        if (it == d->byKey.end())
        {
            return;
        }

        HubLine& line = d->lines.at(it->second);
        Hello hello = *line.hello;
        hello.fields = fields;
        line.hello = std::make_shared<const Hello>(std::move(hello));
        line.due = d->look = true;
    }

    d->wake.notify_all();
}

std::size_t Hub::count(const std::string& kind) const
{
    const std::lock_guard guard(d->lock);

    const auto matches = [&](const auto& l)
    {
        return l.second.who.kind == kind && l.second.hello;
    };

    return std::size_t(std::ranges::count_if(d->lines, matches));
}

std::optional<Transport> Hub::transportOf(const std::string& kind, const std::string& key) const
{
    const std::lock_guard guard(d->lock);
    const auto it = d->byKey.find({ kind, key });

    return it == d->byKey.end() ? std::nullopt : std::optional(d->lines.at(it->second).transport);
}

void Hub::Impl::run()
{
    std::unique_lock guard(lock);
    while (!stopping)
    {
        const auto until = upkeep();
        const std::vector<std::uint64_t> due = dueLines();

        if (due.empty())
        {
            const auto mayGoOn = [this]
            {
                return stopping || look;
            };

            wake.wait_until(guard, until, mayGoOn);
            look = false;
            continue;
        }

        tellAll(due, guard);
    }
}

std::vector<std::uint64_t> Hub::Impl::dueLines() const
{
    std::vector<std::uint64_t> due;

    const auto now = Clock::now();
    for (const auto& [id, line] : lines)
    {
        if (line.due && line.last + line.who.apart <= now)
        {
            due.push_back(id);
        }
    }

    return due;
}

void Hub::Impl::tellAll(const std::vector<std::uint64_t>& due, std::unique_lock<std::mutex>& guard)
{
    int nth = 0;
    for (const std::uint64_t id : due)
    {
        if (stopping)
        {
            return;
        }

        guard.unlock();
        tell(id, nth++);
        guard.lock();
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
        HubLine& line = here->second;

        if (!line.open())
        {
            erase(here);
            continue;
        }

        if (line.queued() > kMostQueued || (!line.hello && now - line.since > opt.greeting))
        {
            line.end("slow");
            erase(here);
            continue;
        }

        if (line.answer && now - line.since >= opt.hold)
        {
            line.say({ {}, opt.offers, {}, {} });
            erase(here);
            continue;
        }

        if (line.stream && now - line.beat >= opt.beat)
        {
            line.stream->send(EventReader::beat());
            line.beat = now;
        }

        if (line.due)
        {
            until = std::min(until, line.last + line.who.apart);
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
        const std::lock_guard guard(lock);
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
    const std::lock_guard guard(lock);
    const auto it = lines.find(id);

    if (it == lines.end())
    {
        return;
    }

    HubLine& line = it->second;

    if (!now)
    {
        line.end("ended");
        return erase(it);
    }

    take(line, id, now->key);

    News news;
    news.offers = opt.offers;

    for (const auto& [topic, version] : now->topics)
    {
        const auto told = line.told.find(topic);
        if (told == line.told.end() || told->second != version)
        {
            news.topics.emplace(topic, version);
        }

        line.told[topic] = version;
    }

    const bool first =
        !std::exchange(line.greeted, true) && !line.answer; // a stream or a WebSocket hears at once that it works
    if (news.topics.empty() && !first)
    {
        return;
    }

    if (!news.topics.empty())
    {
        news.after = std::min<milliseconds>(nth * who.spread, milliseconds(30000));
    }

    line.say(news);

    if (line.answer)
    {
        erase(it);
    }
}

// The newest line with a key has it. The one before is told why it ends, or two machines with one id would take turns.
void Hub::Impl::take(HubLine& l, std::uint64_t id, const std::string& key)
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
