#include "updraft/live/Line.h"

#include "updraft/live/EventReader.h"
#include "updraft/ws_client/Client.h"

#include <algorithm>
#include <utility>

namespace updraft::live
{

using std::chrono::milliseconds;

struct Line::Attempt
{
    EventReader events;
    std::string body;
    int status = 0;
};

Line::Line(io::Scheduler& scheduler, io::HttpClient& http, Options options, Hooks hooks)
    : m_scheduler(scheduler),
      m_http(http),
      m_opt(std::move(options)),
      m_hooks(std::move(hooks)),
      m_open(scheduler),
      m_silence(scheduler),
      m_better(scheduler),
      m_rewatch(scheduler)
{
    const auto callback = [this]
    {
        open();
    };

    m_open.setCallback(callback);

    const auto onSilence = [this]
    {
        ended(0);
    };

    m_silence.setCallback(onSilence);

    const auto tryBetter = [this]
    {
        m_step = 0;
        drop();
        open();
    };

    m_better.setCallback(tryBetter);

    const auto onRewatch = [this]
    {
        drop();
        open();
    };

    m_rewatch.setCallback(onRewatch);
}

Line::~Line()
{
    drop();
}

void Line::watch(const std::vector<std::string>& topics)
{
    Topics now;

    for (const std::string& t : topics)
    {
        now[t] = m_told.contains(t) ? m_told[t] : std::string();
    }

    const auto hasSameTopic = [](const auto& a, const auto& b)
    {
        return a.first == b.first;
    };

    const bool same = std::equal(now.begin(), now.end(), m_told.begin(), m_told.end(), hasSameTopic);
    if (same)
    {
        return;
    }

    m_told = std::move(now);

    if (!m_on || !m_attempt)
    {
        return; // the next hello has it
    }

    if (m_socket)
    {
        m_socket->send(hello());
    }
    else
    {
        m_rewatch.start(milliseconds(50)); // several may change together; a request says it once
    }
}

void Line::start()
{
    if (m_on || m_opt.transports.empty())
    {
        return;
    }

    m_on = true;
    m_step = 0;
    m_failures = 0;
    open();
}

void Line::stop()
{
    m_on = false;
    drop();
    m_open.stop();
    m_better.stop();
    setUp(false);
}

void Line::again()
{
    if (!m_on)
    {
        return;
    }

    drop();
    setUp(false);
    m_step = 0;
    m_failures = 0;
    m_unknown = 0;
    m_offers.clear();
    openIn(milliseconds(0));
}

// The connection goes, whatever it is; nothing it still says is heard.
void Line::drop()
{
    m_attempt.reset();
    m_silence.stop();
    m_rewatch.stop();

    if (const auto call = std::exchange(m_call, nullptr))
    {
        call->abort();

        auto path = [call] {};

        m_scheduler.post(std::move(path)); // this may run inside one of its handlers: it goes afterwards
    }

    if (const auto socket = std::exchange(m_socket, nullptr))
    {
        socket->drop();
    }
}

void Line::open()
{
    if (!m_on)
    {
        return;
    }

    if (m_hooks.allowed && !m_hooks.allowed())
    {
        return openIn(std::chrono::minutes(5));
    }

    m_transport = m_opt.transports[m_step];
    m_attempt = std::make_shared<Attempt>();
    m_since = Clock::now();
    m_greeted = m_replaced = false;

    if (m_transport == Transport::WebSocket)
    {
        openSocket();
    }
    else
    {
        openRequest();
    }
}

std::string Line::hello() const
{
    Hello hello;
    hello.topics = m_told;
    hello.transports = m_opt.transports;

    if (m_hooks.about)
    {
        hello.fields = m_hooks.about();
    }

    return hello.dump();
}

// The socket's events come on its own thread and are passed on to this one; what belongs to an older attempt is
// dropped.
void Line::openSocket()
{
    m_silence.start(m_opt.greeting);

    ws::Client::Options options;
    options.url = m_opt.url;
    options.bearer = m_opt.token;
    options.userAgent = m_opt.userAgent;
    options.headers = m_opt.headers;

    if (m_opt.authorization)
    {
        options.headers.emplace_back("Authorization", m_opt.authorization("GET", m_opt.url, {}));
    }

    options.caFile = m_opt.caFile;
    options.maxMessage = News::kMaxBytes;
    options.idle = std::chrono::duration_cast<std::chrono::seconds>(std::max<Ms>(m_opt.quiet, std::chrono::seconds(2)));
    m_socket = std::make_unique<ws::Client>(std::move(options));
    m_socket->send(hello()); // goes out once it is open

    const auto here = [attempt = std::weak_ptr<Attempt>(m_attempt), &scheduler = m_scheduler](auto f)
    {
        auto path = [attempt, f = std::move(f)]
        {
            if (!attempt.expired())
            {
                f();
            }
        };

        scheduler.post(std::move(path));
    };

    ws::Client::Events events;

    events.received = [this, here](std::string m)
    {
        auto ours = [this, m = std::move(m)]
        {
            heard(m);
        };

        here(std::move(ours));
    };

    events.closed = [this, here](const std::string&)
    {
        const auto ours = [this]
        {
            ended(m_socket->status() == 101 ? 0 : m_socket->status());
        };

        here(ours);
    };

    m_socket->open(std::move(events));
}

void Line::openRequest()
{
    const bool stream = m_transport == Transport::Events;

    if (stream)
    {
        m_silence.start(m_opt.greeting);
    }

    io::HttpClient::Handlers handlers;
    const std::weak_ptr<Attempt> attempt = m_attempt;

    handlers.onResponse = [this, attempt](const io::HttpResponse& answer)
    {
        if (const auto held = current(attempt))
        {
            held->status = answer.status;
        }

        return true;
    };

    handlers.onData = [this, attempt, stream](std::string_view chunk)
    {
        return received(attempt, chunk, stream);
    };

    handlers.onDone = [this, attempt, stream](const base::Error* error)
    {
        answered(attempt, error, stream);
    };

    m_call = m_http.send(request(stream), std::move(handlers));
}

io::HttpRequest Line::request(bool stream) const
{
    io::HttpRequest request;
    request.method = "POST";
    request.url = m_opt.url;

    for (const auto& [name, value] : m_opt.headers)
    {
        request.setHeader(name, value);
    }

    request.setHeader("Content-Type", "application/json");
    request.setHeader("Accept", stream ? "text/event-stream" : "application/json");
    request.setHeader("User-Agent", m_opt.userAgent);

    if (!m_opt.token.empty())
    {
        request.setHeader("Authorization", "Bearer " + m_opt.token);
    }

    request.timeoutMs = int(m_opt.quiet.count());
    request.body = hello();

    if (m_opt.authorization)
    {
        request.setHeader("Authorization", m_opt.authorization(request.method, request.url, request.body));
    }

    return request;
}

std::shared_ptr<Line::Attempt> Line::current(const std::weak_ptr<Attempt>& attempt) const
{
    const auto held = attempt.lock();

    return held && held == m_attempt ? held : nullptr;
}

bool Line::received(std::weak_ptr<Attempt> attempt, std::string_view chunk, bool stream)
{
    const auto held = current(attempt);

    if (!held)
    {
        return false;
    }

    if (!stream || held->status != 200)
    {
        held->body.append(chunk);
        return held->body.size() <= News::kMaxBytes;
    }

    std::vector<std::string> events;
    const bool ok = held->events.feed(chunk, &events);

    for (const std::string& text : events)
    {
        if (current(attempt))
        {
            heard(text);
        }
    }

    return ok;
}

void Line::answered(std::weak_ptr<Attempt> attempt, const base::Error* error, bool stream)
{
    const auto held = current(attempt);

    if (!held)
    {
        return;
    }

    if (!stream && !error && held->status == 200)
    {
        heard(held->body);
    }

    if (current(attempt))
    {
        ended(!error || held->status != 200 ? held->status : 0);
    }
}

void Line::heard(const std::string& text)
{
    const auto news = News::parse(text);

    if (!news)
    {
        return ended(0);
    }

    const auto attempt = m_attempt;

    m_greeted = true;
    m_unknown = 0;
    m_replaced = !news->over.empty();

    if (m_transport != Transport::Poll)
    {
        m_silence.stop(); // the transport's own limits hold from here
    }

    if (!news->offers.empty())
    {
        m_offers = news->offers;
    }

    if (m_step > 0 && !m_better.isActive())
    {
        m_better.start(m_opt.better);
    }

    if (m_step == 0)
    {
        m_better.stop();
    }

    setUp(true);

    Topics changed;

    for (const auto& [topic, version] : news->topics)
    {
        const auto it = m_told.find(topic);

        if (it == m_told.end() || it->second == version)
        {
            continue; // not watched any more, or heard before
        }

        it->second = version;
        changed.emplace(topic, version);
    }

    if (attempt == m_attempt && !changed.empty())
    {
        m_hooks.news(changed, news->after);
    }
}

void Line::ended(int status)
{
    if (!m_attempt)
    {
        return;
    }

    const auto lasted = Clock::now() - m_since;
    const bool answered = m_transport == Transport::Poll && status == 200 && m_greeted && !m_replaced;

    drop();

    if (answered)
    {
        // that is how this transport works: ask again, though never in a tight loop
        m_failures = 0;
        return openIn(lasted < milliseconds(500) ? milliseconds(200) : milliseconds(0));
    }

    const bool refused = status == 401 || status == 403;
    const bool busy = status == 429 || status == 503;

    if (status >= 400 && !refused && !busy)
    {
        ++m_unknown;
    }

    if (!m_greeted && !refused && !busy && stepDown())
    {
        return openIn(milliseconds(0));
    }

    setUp(false);

    if (m_greeted && lasted >= m_opt.healthy && !m_replaced)
    {
        m_failures = 0;
        return openIn(milliseconds(std::int64_t(random(0, 1000))));
    }

    // a server without a live channel, or a proxy that lets none through, answers "no such thing" to all of them
    const bool old = m_unknown >= int(m_opt.transports.size());

    if (!m_greeted)
    {
        m_step = 0;
        m_offers.clear(); // the server may have been set up anew: the next round tries them all
    }

    m_unknown = 0;
    openIn(old          ? milliseconds(std::chrono::hours(1))
           : m_replaced ? std::max<Ms>(backoff(), 30 * m_opt.retry)
                        : backoff());

    if (refused && m_hooks.refused)
    {
        m_hooks.refused(status);
    }

    if (status == 0 && !m_greeted && m_hooks.unanswered)
    {
        m_hooks.unanswered();
    }
}

// To the next transport that the server has, as far as it said.
bool Line::stepDown()
{
    for (std::size_t s = m_step + 1; s < m_opt.transports.size(); ++s)
    {
        if (!m_offers.empty() && std::find(m_offers.begin(), m_offers.end(), m_opt.transports[s]) == m_offers.end())
        {
            continue;
        }

        m_step = s;
        return true;
    }

    return false;
}

Line::Ms Line::backoff()
{
    const double wait = double(m_opt.retry.count()) * double(1 << std::min(m_failures++, 12));

    return milliseconds(std::int64_t(std::min(wait, double(m_opt.longestRetry.count())) * random(0.5, 1.5)));
}

void Line::openIn(Ms delay)
{
    if (m_on)
    {
        m_open.start(delay);
    }
}

void Line::setUp(bool up)
{
    if (m_up == up)
    {
        return;
    }

    m_up = up;

    if (m_hooks.changed)
    {
        m_hooks.changed(up);
    }
}

} // namespace updraft::live
