#include "updraft/transfer/DownloadManager.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/state/StateDb.h"

#include <algorithm>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <optional>
#include <random>

namespace updraft
{

using base::Error;
using base::Fs;
using base::Text;
using Clock = std::chrono::steady_clock;
namespace fs = std::filesystem;

struct DownloadManager::Task
{
    int id = 0;
    DownloadRequest req;
    State state = State::Queued;
    int attempts = 0;
    std::fstream part;
    std::unique_ptr<base::Sha256> hash;
    std::int64_t received = 0; // bytes in .part
    std::int64_t total = -1;
    std::shared_ptr<io::HttpCall> call;
    io::HttpResponse response; // head of the current response (status 0 until it arrives)
    int generation = 0;        // bumped per request, so a late callback of an earlier one is ignored
    std::string origin;
    bool bodyAccepted = false; // response is 200/206 and we are writing
    bool cancelled = false;
    io::Scheduler::TimerId throttle = 0;   // paces a rate-limited download
    io::Scheduler::TimerId retryTimer = 0; // the back-off before the next attempt
    std::optional<Clock::time_point> progressAt, rateAt;
    std::int64_t rateBytes = 0;
    double rate = 0;

    std::string partPath() const { return req.destPath + ".part"; }
};

namespace
{

// Tables and small parsers the manager needs; static members of one class, as everywhere here.
class Http206
{
public:
    static const char* stateName(DownloadManager::State s)
    {
        switch (s)
        {
        case DownloadManager::State::Queued:
            return "queued";
        case DownloadManager::State::Active:
            return "active";
        case DownloadManager::State::Waiting:
            return "waiting";
        case DownloadManager::State::Done:
            return "done";
        case DownloadManager::State::Failed:
            return "failed";
        case DownloadManager::State::Cancelled:
            return "paused";
        }

        return "unknown";
    }

    static bool isRetryableStatus(int s) { return s == 408 || s == 429 || (s >= 500 && s <= 599); }

    static bool hasHeader(const io::HttpResponse& r, std::string_view name)
    {
        for (const auto& h : r.headers)
        {
            if (io::HttpClient::headerNameEquals(h.name, name))
            {
                return true;
            }
        }

        return false;
    }

    // The first "bytes <first>-<last>/<length|*>" in a Content-Range value (white space after "bytes" required).
    struct Range
    {
        std::int64_t first = 0;
        std::int64_t length = -1;
    }; // length -1 = '*'

    static std::optional<Range> contentRange(std::string_view v)
    {
        for (std::size_t at = v.find("bytes"); at != std::string_view::npos; at = v.find("bytes", at + 1))
        {
            if (auto r = rangeAt(v.substr(at + 5)))
            {
                return r;
            }
        }

        return std::nullopt;
    }

private:
    static bool digits(std::string_view& s, std::string* out)
    {
        std::size_t n = 0;

        while (n < s.size() && s[n] >= '0' && s[n] <= '9')
        {
            ++n;
        }

        if (!n)
        {
            return false;
        }

        *out = std::string(s.substr(0, n));
        s.remove_prefix(n);
        return true;
    }

    static std::optional<Range> rangeAt(std::string_view s)
    {
        std::size_t sp = 0;

        while (sp < s.size() &&
               (s[sp] == ' ' || s[sp] == '\t' || s[sp] == '\n' || s[sp] == '\r' || s[sp] == '\f' || s[sp] == '\v'))
        {
            ++sp;
        }

        if (!sp)
        {
            return std::nullopt;
        }

        s.remove_prefix(sp);
        std::string a, b, c;

        if (!digits(s, &a) || s.empty() || s[0] != '-')
        {
            return std::nullopt;
        }

        s.remove_prefix(1);

        if (!digits(s, &b) || s.empty() || s[0] != '/')
        {
            return std::nullopt;
        }

        s.remove_prefix(1);
        Range r;

        if (!Text::toInt64(a, &r.first))
        {
            r.first = -1;
        }

        if (!s.empty() && s[0] == '*')
        {
            return r;
        }

        if (!digits(s, &c))
        {
            return std::nullopt;
        }

        if (!Text::toInt64(c, &r.length))
        {
            r.length = 0;
        }

        return r;
    }
};

std::int64_t msSince(Clock::time_point t)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
}

} // namespace

DownloadManager::DownloadManager(io::HttpClient& http, io::Scheduler& scheduler, StateDb* db)
    : m_http(http),
      m_s(scheduler),
      m_db(db)
{
    m_factory = [](const std::string& u)
    {
        io::HttpRequest r;
        r.url = u;
        return r;
    };
}

DownloadManager::~DownloadManager()
{
    *m_alive = false;

    for (auto& [id, t] : m_tasks)
    {
        closeReply(*t);

        if (t->retryTimer)
        {
            m_s.cancel(t->retryTimer);
        }
    }
}

DownloadManager::Task* DownloadManager::task(int id)
{
    auto it = m_tasks.find(id);
    return it == m_tasks.end() ? nullptr : it->second.get();
}

DownloadManager::State DownloadManager::state(int id) const
{
    auto it = m_tasks.find(id);
    return it == m_tasks.end() ? State::Failed : it->second->state;
}

void DownloadManager::schedulePump()
{
    if (m_pumpPosted)
    {
        return;
    }

    m_pumpPosted = true;
    m_s.post(
        [this, alive = std::weak_ptr<bool>(m_alive)]
        {
            if (alive.expired())
            {
                return;
            }

            m_pumpPosted = false;
            pump();
        });
}

int DownloadManager::enqueue(const DownloadRequest& req)
{
    const std::string sha = Text::lower(req.expectedSha256);
    int id = 0;

    if (m_db)
    {
        id = m_db->createDownload(req.request.url, req.destPath, req.expectedSize, sha);

        if (id <= 0)
        {
            return 0;
        }
    }
    else
    {
        id = m_nextLocalId++;
    }

    auto t = std::make_unique<Task>();
    t->id = id;
    t->req = req;
    t->req.expectedSha256 = sha;
    m_tasks[id] = std::move(t);
    m_queue.push_back(id);
    schedulePump();
    return id;
}

bool DownloadManager::resume(int id)
{
    if (Task* existing = task(id))
    {
        if (existing->state == State::Active || existing->state == State::Queued || existing->state == State::Waiting)
        {
            return true;
        }

        if (existing->state == State::Done)
        {
            return false;
        }

        existing->cancelled = false;
        existing->attempts = 0;
        existing->state = State::Queued;
        m_queue.push_back(id);
        schedulePump();
        return true;
    }

    if (!m_db)
    {
        return false;
    }

    const auto rec = m_db->download(id);

    if (!rec || rec->state == "done")
    {
        return false;
    }

    auto t = std::make_unique<Task>();
    t->id = id;
    t->req.request = m_factory(rec->url);
    t->req.destPath = rec->dest;
    t->req.expectedSize = rec->size;
    t->req.expectedSha256 = rec->sha256;
    m_tasks[id] = std::move(t);
    m_queue.push_back(id);
    schedulePump();
    return true;
}

void DownloadManager::cancel(int id)
{
    Task* t = task(id);

    if (!t || t->state == State::Done || t->state == State::Failed || t->state == State::Cancelled)
    {
        return;
    }

    t->cancelled = true;
    std::erase(m_queue, id);

    if (t->retryTimer)
    {
        m_s.cancel(std::exchange(t->retryTimer, 0));
    }

    closeReply(*t);

    if (t->part.is_open())
    {
        t->part.flush();
        t->part.close();
    }

    setState(*t, State::Cancelled);

    if (m_events.failed)
    {
        m_events.failed(id, Error
        {
            Error::Kind::Cancelled,
            "cancelled"
        });
    }

    schedulePump();
}

void DownloadManager::pump()
{
    int active = 0;

    for (const auto& [id, t] : m_tasks)
    {
        if (t->state == State::Active || t->state == State::Waiting)
        {
            ++active;
        }
    }

    while (active < m_options.maxConcurrent && !m_queue.empty())
    {
        Task* t = task(m_queue.front());
        m_queue.pop_front();

        if (!t || t->state != State::Queued)
        {
            continue;
        }

        ++active;
        start(*t);
    }
}

bool DownloadManager::openPart(Task& t, bool truncate)
{
    if (t.part.is_open())
    {
        t.part.close();
    }

    Fs::makeDirs(Fs::utf8(Fs::path(Fs::absolutePath(t.req.destPath)).parent_path()));
    t.hash = std::make_unique<base::Sha256>();
    t.received = 0;
    const fs::path p = Fs::path(t.partPath());

    std::error_code ec;
    if (truncate || !fs::exists(p, ec))
    {
        t.part.open(p, std::ios::out | std::ios::trunc | std::ios::binary);
        return t.part.is_open();
    }

    t.part.open(p, std::ios::in | std::ios::out | std::ios::binary);

    if (!t.part.is_open())
    {
        return false;
    }

    // Re-hash what is already on disk so the final digest covers the whole file.
    std::string buf(64 * 1024, '\0');
    while (t.part.read(buf.data(), std::streamsize(buf.size())) || t.part.gcount() > 0)
    {
        const auto n = static_cast<std::size_t>(t.part.gcount());
        t.hash->add(std::string_view(buf.data(), n));
        t.received += std::int64_t(n);
    }

    if (t.part.bad())
    {
        return false;
    }

    t.part.clear();
    t.part.seekp(t.received);
    return bool(t.part);
}

void DownloadManager::start(Task& t)
{
    ++t.attempts;
    t.cancelled = false;
    setState(t, State::Active);

    // An existing .part larger than expected is junk.
    std::error_code ec;
    const auto partSize = fs::file_size(Fs::path(t.partPath()), ec);
    const bool truncate = !ec && t.req.expectedSize >= 0 && std::int64_t(partSize) > t.req.expectedSize;
    if (!openPart(t, truncate))
    {
        fail(t, Error
        {
            Error::Kind::Io,
            "cannot open " + t.partPath()
        });
        return;
    }

    if (t.req.expectedSize >= 0 && t.received == t.req.expectedSize)
    {
        completeOrFail(t); // already fully downloaded before a restart
        return;
    }

    io::HttpRequest req = t.req.request;

    if (t.received > 0)
    {
        req.setHeader("Range", "bytes=" + std::to_string(t.received) + "-");
    }

    t.origin = t.req.request.url;
    t.rateAt = t.progressAt = Clock::now();
    t.rateBytes = 0;
    startRequest(t, req, 5);
}

// A rate-limited download reads a tenth of the budget every 100 ms.
void DownloadManager::armThrottle(Task& t)
{
    if (m_options.maxBytesPerSec <= 0 || t.throttle)
    {
        return;
    }

    const int id = t.id;
    t.throttle = m_s.after(std::chrono::milliseconds(100),
                           [this, id]
                           {
                               Task* tt = task(id);

                               if (!tt)
                               {
                                   return;
                               }

                               tt->throttle = 0;
                               armThrottle(*tt);
                               readAvailable(*tt, m_options.maxBytesPerSec / 10);
                           });
}

void DownloadManager::startRequest(Task& t, const io::HttpRequest& request, int hopsLeft)
{
    io::HttpRequest req = request;

    // Without an inactivity timeout a silently stalled connection would hang forever.
    if (req.timeoutMs == 0 && m_options.transferTimeoutMs > 0)
    {
        req.timeoutMs = m_options.transferTimeoutMs;
    }

    if (m_options.maxBytesPerSec > 0)
    {
        req.allowHttp2 = false;
        req.readBufferBytes = std::size_t(std::max<std::int64_t>(16 * 1024, m_options.maxBytesPerSec / 10));
    }

    t.bodyAccepted = false;
    t.response = {};
    const int id = t.id, gen = ++t.generation;
    auto live = [this, id, gen]() -> Task*
    {
        Task* tt = task(id);
        return tt && tt->generation == gen && tt->call ? tt : nullptr;
    };

    armThrottle(t);

    io::HttpClient::Handlers h;
    h.onResponse = [this, live](const io::HttpResponse& r)
    {
        if (Task* tt = live())
        {
            tt->response = r;
            onResponseHead(*tt);
        }

        return true;
    };

    h.onReadable = [this, live]
    {
        if (Task* tt = live(); tt && m_options.maxBytesPerSec <= 0)
        {
            readAvailable(*tt, -1);
        }
    };

    h.onDone = [this, live, req, hopsLeft](const base::Error* e)
    {
        Task* tt = live();

        if (!tt || tt->cancelled)
        {
            return;
        }

        if (!e && tt->response.status >= 300 && tt->response.status < 400 &&
            Http206::hasHeader(tt->response, "Location"))
        {
            return redirect(*tt, req, hopsLeft);
        }

        onReplyFinished(*tt, e);
    };

    t.call = m_http.send(req, std::move(h));
}

void DownloadManager::redirect(Task& t, const io::HttpRequest& req, int hopsLeft)
{
    t.call.reset();
    const int status = t.response.status;

    if (!t.req.redirects)
    {
        return fail(t, Error
        {
            Error::Kind::Http,
            "answered with a redirect",
            status
        });
    }

    const auto d = base::Redirect::check(t.origin, t.response.url, t.response.header("Location"));

    if (d.allowed && !t.req.allowedHosts.empty())
    {
        const auto u = base::Url::parse(d.target);
        const std::string host = u ? u->host() : std::string();
        const bool ok = std::any_of(t.req.allowedHosts.begin(), t.req.allowedHosts.end(),
                                    [&](const std::string& a)
                                    {
                                        return Text::equalsIgnoreCase(a, host);
                                    });
        if (!ok)
        {
            fail(t, Error
            {
                Error::Kind::Http,
                "redirected to " + host + ", which is not an allowed download host",
                status
            });
            return;
        }
    }

    if (hopsLeft <= 0 || !d.allowed)
    {
        fail(t, Error
        {
            Error::Kind::Http,
            hopsLeft <= 0 ? std::string("too many redirects") : d.reason,
            status
        });
        return;
    }

    io::HttpRequest next = req;
    next.url = d.target;

    if (d.stripAuth)
    {
        next.setHeader("Authorization", "");
    }

    startRequest(t, next, hopsLeft - 1);
}

// 206: the server must resume exactly where we asked; anything else restarts from zero on the next attempt.
bool DownloadManager::acceptPartial(Task& t)
{
    const auto r = Http206::contentRange(t.response.header("Content-Range"));

    if (!r || r->first != t.received)
    {
        openPart(t, true);
        persist(t);
        closeReply(t);
        retryOrFail(t, Error
        {
            Error::Kind::Http,
            "server returned an unexpected Content-Range",
            206
        });
        return false;
    }

    if (r->length >= 0)
    {
        t.total = r->length;
    }

    return true;
}

// 200 after asking for a range: the range was ignored, so start over.
bool DownloadManager::acceptFull(Task& t)
{
    if (t.received > 0 && !openPart(t, true))
    {
        closeReply(t);
        fail(t, Error
        {
            Error::Kind::Io,
            "cannot open " + t.partPath()
        });
        return false;
    }

    std::int64_t len = -1;
    const bool ok = Text::toInt64(Text::trimmed(t.response.header("Content-Length")), &len);
    t.total = ok && len >= 0 ? len : t.req.expectedSize;
    return true;
}

void DownloadManager::onResponseHead(Task& t)
{
    if (t.bodyAccepted)
    {
        return;
    }

    const int status = t.response.status;

    if (status == 206 && !acceptPartial(t))
    {
        return;
    }

    if (status == 200 && !acceptFull(t))
    {
        return;
    }

    t.bodyAccepted = status == 200 || status == 206;

    if (t.bodyAccepted && t.req.expectedSize >= 0 && t.total >= 0 && t.total != t.req.expectedSize)
    {
        closeReply(t);
        fail(t, Error
        {
            Error::Kind::SizeMismatch,
            "server reports " + std::to_string(t.total) +
                " bytes, manifest says " + std::to_string(t.req.expectedSize)
        });
    }
}

bool DownloadManager::writeChunk(Task& t, const std::string& chunk)
{
    const auto n = std::int64_t(chunk.size());

    if (t.req.expectedSize >= 0 && t.received + n > t.req.expectedSize)
    {
        closeReply(t);
        openPart(t, true);
        persist(t);
        fail(t, Error
        {
            Error::Kind::SizeMismatch,
            "server sent more data than expected"
        });
        return false;
    }

    if (!t.part.write(chunk.data(), std::streamsize(n)))
    {
        closeReply(t);
        fail(t, Error
        {
            Error::Kind::Io,
            "write failed: " + t.partPath()
        });
        return false;
    }

    t.hash->add(chunk);
    t.received += n;
    t.rateBytes += n;
    return true;
}

void DownloadManager::readAvailable(Task& t, std::int64_t budget)
{
    if (!t.call || !t.bodyAccepted)
    {
        return;
    }

    auto avail = std::int64_t(t.call->available());

    if (budget >= 0)
    {
        avail = std::min(avail, budget);
    }

    while (avail > 0)
    {
        const std::string data = t.call->read(std::size_t(std::min<std::int64_t>(avail, 256 * 1024)));

        if (data.empty())
        {
            break;
        }

        avail -= std::int64_t(data.size());

        if (!writeChunk(t, data))
        {
            return;
        }
    }

    emitProgress(t, false);
}

void DownloadManager::onReplyFinished(Task& t, const base::Error* error)
{
    if (t.throttle)
    {
        m_s.cancel(std::exchange(t.throttle, 0));
    }

    const int status = t.response.status;

    if (t.bodyAccepted)
    {
        readAvailable(t, -1); // drain whatever is buffered
    }

    t.call.reset();

    if (t.state != State::Active)
    {
        return; // failed while reading
    }

    t.part.flush();
    persist(t);

    // A transport failure (including the inactivity timeout) is retryable like any other network failure.
    if (error && (status == 0 || t.bodyAccepted))
    {
        retryOrFail(t, Error
        {
            Error::Kind::Network,
            error->message,
            status
        });
        return;
    }

    if (status == 416)
    {
        // Our .part may already be complete, or the remote file changed: verify, else restart.
        if (t.req.expectedSize >= 0 && t.received == t.req.expectedSize)
        {
            return completeOrFail(t);
        }

        openPart(t, true);
        persist(t);
        retryOrFail(t, Error
        {
            Error::Kind::Http,
            "range not satisfiable",
            416
        });
        return;
    }

    if (!t.bodyAccepted)
    {
        const Error e
        {
            status == 404 ? Error::Kind::NotFound : Error::Kind::Http,
            "HTTP " + std::to_string(status),
            status
        };

        if (Http206::isRetryableStatus(status))
        {
            retryOrFail(t, e);
        }
        else
        {
            fail(t, e);
        }

        return;
    }

    if (t.total >= 0 && t.received < t.total)
    {
        retryOrFail(t, Error
        {
            Error::Kind::Network,
            "connection closed early",
            status
        });
        return;
    }

    completeOrFail(t);
}

void DownloadManager::completeOrFail(Task& t)
{
    t.part.flush();
    std::error_code ec;

    if (t.req.expectedSize >= 0 && t.received != t.req.expectedSize)
    {
        t.part.close();
        fs::remove(Fs::path(t.partPath()), ec);

        const Error e
        {
            Error::Kind::SizeMismatch,
            "got " + std::to_string(t.received) + " bytes, expected " + std::to_string(t.req.expectedSize)
        };

        if (m_options.retryMismatch)
        {
            retryOrFail(t, e);
        }
        else
        {
            fail(t, e);
        }

        return;
    }

    const std::string digest = base::Crypto::toHex(t.hash->finish());
    t.hash = std::make_unique<base::Sha256>();

    if (!t.req.expectedSha256.empty() && digest != t.req.expectedSha256)
    {
        t.part.close();
        fs::remove(Fs::path(t.partPath()), ec);

        const Error e
        {
            Error::Kind::HashMismatch,
            "sha256 mismatch: got " + digest
        };

        if (m_options.retryMismatch)
        {
            retryOrFail(t, e);
        }
        else
        {
            fail(t, e);
        }

        return;
    }

    t.part.close();
    fs::remove(Fs::path(t.req.destPath), ec);
    fs::rename(Fs::path(t.partPath()), Fs::path(t.req.destPath), ec);

    if (ec)
    {
        fail(t, Error
        {
            Error::Kind::Io,
            "cannot move download into place: " + t.req.destPath
        });
        return;
    }

    emitProgress(t, true);
    setState(t, State::Done);

    if (m_events.finished)
    {
        m_events.finished(t.id, t.req.destPath);
    }

    schedulePump();
}

std::int64_t DownloadManager::retryDelayMs(int attempts) const
{
    static std::mt19937_64 rng
    {
        std::random_device{}()
    };

    const int exp = std::min(attempts - 1, 16);
    const std::int64_t delay =
        std::min<std::int64_t>(std::int64_t(m_options.baseRetryDelayMs) << exp, m_options.maxRetryDelayMs);
    return delay + std::uniform_int_distribution<std::int64_t>(0, delay / 4)(rng); // jitter
}

void DownloadManager::retryOrFail(Task& t, const Error& e)
{
    if (t.attempts >= m_options.maxAttempts)
    {
        fail(t, e);
        return;
    }

    if (t.part.is_open())
    {
        t.part.close();
    }

    setState(t, State::Waiting, e.message);

    if (t.retryTimer)
    {
        m_s.cancel(t.retryTimer);
    }

    const int id = t.id;
    t.retryTimer = m_s.after(std::chrono::milliseconds(retryDelayMs(t.attempts)),
                             [this, id]
                             {
                                 Task* tt = task(id);

                                 if (!tt)
                                 {
                                     return;
                                 }

                                 tt->retryTimer = 0;

                                 if (tt->state == State::Waiting)
                                 {
                                     start(*tt);
                                 }
                             });
}

void DownloadManager::fail(Task& t, const Error& e)
{
    closeReply(t);

    if (t.part.is_open())
    {
        t.part.close();
    }

    setState(t, State::Failed, e.message);

    if (m_events.failed)
    {
        m_events.failed(t.id, e);
    }

    schedulePump();
}

void DownloadManager::closeReply(Task& t)
{
    if (t.throttle)
    {
        m_s.cancel(std::exchange(t.throttle, 0));
    }

    if (auto call = std::move(t.call))
    {
        call->abort();
    }
}

void DownloadManager::setState(Task& t, State s, const std::string& error)
{
    if (t.state == s && error.empty())
    {
        return;
    }

    t.state = s;
    persist(t, error);

    if (m_events.stateChanged)
    {
        m_events.stateChanged(t.id, s);
    }
}

void DownloadManager::persist(Task& t, const std::string& error)
{
    if (m_db)
    {
        m_db->updateDownload(t.id, t.received, Http206::stateName(t.state), t.attempts, error);
    }
}

void DownloadManager::emitProgress(Task& t, bool force)
{
    const std::int64_t elapsed = t.rateAt ? msSince(*t.rateAt) : 0;
    if (elapsed >= 500)
    {
        const double inst = double(t.rateBytes) * 1000.0 / double(elapsed);
        t.rate = t.rate <= 0 ? inst : 0.7 * t.rate + 0.3 * inst;
        t.rateBytes = 0;
        t.rateAt = Clock::now();
    }

    if (!force && t.progressAt && msSince(*t.progressAt) < m_options.progressIntervalMs)
    {
        return;
    }

    t.progressAt = Clock::now();
    persist(t);

    if (m_events.progress)
    {
        m_events.progress(
            DownloadProgress{ t.id, t.received, t.total >= 0 ? t.total : t.req.expectedSize, t.rate, t.attempts });
    }
}

} // namespace updraft
