#include "updraft/transfer/DownloadManager.h"

#include "Http206.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Redirect.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadProgress.h"
#include "updraft/transfer/DownloadRequest.h"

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
    std::optional<Clock::time_point> progressAt;
    std::optional<Clock::time_point> rateAt;
    std::int64_t rateBytes = 0;
    double rate = 0;

    std::string partPath() const { return req.destPath + ".part"; }
};

std::int64_t DownloadManager::msSince(Clock::time_point t)
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - t).count();
}

DownloadManager::DownloadManager(io::HttpClient& http, io::Scheduler& scheduler, StateDb* db)
    : m_http(http),
      m_s(scheduler),
      m_db(db)
{
    m_factory = [](const std::string& u)
    {
        io::HttpRequest request;
        request.url = u;

        return request;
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

    auto path = [this, alive = std::weak_ptr<bool>(m_alive)]
    {
        if (alive.expired())
        {
            return;
        }

        m_pumpPosted = false;
        pump();
    };

    m_s.post(std::move(path));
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

    auto task = std::make_unique<Task>();
    task->id = id;
    task->req = req;
    task->req.expectedSha256 = sha;

    m_tasks[id] = std::move(task);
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

    auto task = std::make_unique<Task>();
    task->id = id;
    task->req.request = m_factory(rec->url);
    task->req.destPath = rec->dest;
    task->req.expectedSize = rec->size;
    task->req.expectedSha256 = rec->sha256;

    m_tasks[id] = std::move(task);
    m_queue.push_back(id);
    schedulePump();
    return true;
}

void DownloadManager::cancel(int id)
{
    Task* currentTask = task(id);

    if (!currentTask || currentTask->state == State::Done || currentTask->state == State::Failed ||
        currentTask->state == State::Cancelled)
    {
        return;
    }

    currentTask->cancelled = true;
    std::erase(m_queue, id);

    if (currentTask->retryTimer)
    {
        m_s.cancel(std::exchange(currentTask->retryTimer, 0));
    }

    closeReply(*currentTask);

    if (currentTask->part.is_open())
    {
        currentTask->part.flush();
        currentTask->part.close();
    }

    setState(*currentTask, State::Cancelled);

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
        Task* currentTask = task(m_queue.front());

        m_queue.pop_front();

        if (!currentTask || currentTask->state != State::Queued)
        {
            continue;
        }

        ++active;
        start(*currentTask);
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

    const fs::path path = Fs::path(t.partPath());

    std::error_code ec;
    if (truncate || !fs::exists(path, ec))
    {
        t.part.open(path, std::ios::out | std::ios::trunc | std::ios::binary);
        return t.part.is_open();
    }

    t.part.open(path, std::ios::in | std::ios::out | std::ios::binary);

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

    auto callback = [this, id]
    {
        Task* tt = task(id);

        if (!tt)
        {
            return;
        }

        tt->throttle = 0;
        armThrottle(*tt);
        readAvailable(*tt, m_options.maxBytesPerSec / 10);
    };

    t.throttle = m_s.after(std::chrono::milliseconds(100), std::move(callback));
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

    const int id = t.id;
    const int gen = ++t.generation;

    auto live = [this, id, gen]() -> Task*
    {
        Task* tt = task(id);

        return tt && tt->generation == gen && tt->call ? tt : nullptr;
    };

    armThrottle(t);

    io::HttpClient::Handlers handlers;

    handlers.onResponse = [this, live](const io::HttpResponse& r)
    {
        if (Task* tt = live())
        {
            tt->response = r;
            onResponseHead(*tt);
        }

        return true;
    };

    handlers.onReadable = [this, live]
    {
        if (Task* tt = live(); tt && m_options.maxBytesPerSec <= 0)
        {
            readAvailable(*tt, -1);
        }
    };

    handlers.onDone = [this, live, req, hopsLeft](const base::Error* e)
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

    t.call = m_http.send(req, std::move(handlers));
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

    const auto checked = base::Redirect::check(t.origin, t.response.url, t.response.header("Location"));

    if (checked.allowed && !t.req.allowedHosts.empty())
    {
        const auto url = base::Url::parse(checked.target);
        const std::string host = url ? url->host() : std::string();

        const auto matches = [&](const std::string& a)
        {
            return Text::equalsIgnoreCase(a, host);
        };

        const bool ok = std::ranges::any_of(t.req.allowedHosts, matches);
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

    if (hopsLeft <= 0 || !checked.allowed)
    {
        fail(t, Error
        {
            Error::Kind::Http,
            hopsLeft <= 0 ? std::string("too many redirects") : checked.reason,
            status
        });
        return;
    }

    io::HttpRequest next = req;
    next.url = checked.target;

    if (checked.stripAuth)
    {
        next.setHeader("Authorization", "");
    }

    startRequest(t, next, hopsLeft - 1);
}

// 206: the server must resume exactly where we asked; anything else restarts from zero on the next attempt.
bool DownloadManager::acceptPartial(Task& t)
{
    const auto contentRange = Http206::contentRange(t.response.header("Content-Range"));

    if (!contentRange || contentRange->first != t.received)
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

    if (contentRange->length >= 0)
    {
        t.total = contentRange->length;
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
    const auto result = std::int64_t(chunk.size());

    if (t.req.expectedSize >= 0 && t.received + result > t.req.expectedSize)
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

    if (!t.part.write(chunk.data(), std::streamsize(result)))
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
    t.received += result;
    t.rateBytes += result;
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

void DownloadManager::onReplyFinished(Task& download, const base::Error* error)
{
    if (download.throttle)
    {
        m_s.cancel(std::exchange(download.throttle, 0));
    }

    const int status = download.response.status;

    if (download.bodyAccepted)
    {
        readAvailable(download, -1); // drain whatever is buffered
    }

    download.call.reset();

    if (download.state != State::Active)
    {
        return; // failed while reading
    }

    download.part.flush();
    persist(download);

    // A transport failure (including the inactivity timeout) is retryable like any other network failure.
    if (error && (status == 0 || download.bodyAccepted))
    {
        retryOrFail(download, Error
        {
            Error::Kind::Network,
            error->message,
            status
        });
        return;
    }

    if (status == 416)
    {
        return onRangeRefused(download);
    }

    if (!download.bodyAccepted)
    {
        return onBadStatus(download, status);
    }

    if (download.total >= 0 && download.received < download.total)
    {
        retryOrFail(download, Error
        {
            Error::Kind::Network,
            "connection closed early",
            status
        });
        return;
    }

    completeOrFail(download);
}

void DownloadManager::onRangeRefused(Task& download)
{
    // Our .part may already be complete, or the remote file changed: verify, else restart.
    if (download.req.expectedSize >= 0 && download.received == download.req.expectedSize)
    {
        return completeOrFail(download);
    }

    openPart(download, true);
    persist(download);
    retryOrFail(download, Error
    {
        Error::Kind::Http,
        "range not satisfiable",
        416
    });
}

void DownloadManager::onBadStatus(Task& download, int status)
{
    const Error error
    {
        status == 404 ? Error::Kind::NotFound : Error::Kind::Http,
        "HTTP " + std::to_string(status),
        status
    };

    if (Http206::isRetryableStatus(status))
    {
        retryOrFail(download, error);
    }
    else
    {
        fail(download, error);
    }
}

void DownloadManager::completeOrFail(Task& t)
{
    t.part.flush();

    std::error_code ec;

    if (t.req.expectedSize >= 0 && t.received != t.req.expectedSize)
    {
        t.part.close();
        fs::remove(Fs::path(t.partPath()), ec);

        const Error error
        {
            Error::Kind::SizeMismatch,
            "got " + std::to_string(t.received) + " bytes, expected " +
                std::to_string(t.req.expectedSize)
        };

        if (m_options.retryMismatch)
        {
            retryOrFail(t, error);
        }
        else
        {
            fail(t, error);
        }

        return;
    }

    const std::string digest = base::Crypto::toHex(t.hash->finish());

    t.hash = std::make_unique<base::Sha256>();

    if (!t.req.expectedSha256.empty() && digest != t.req.expectedSha256)
    {
        t.part.close();
        fs::remove(Fs::path(t.partPath()), ec);

        const Error error
        {
            Error::Kind::HashMismatch,
            "sha256 mismatch: got " + digest
        };

        if (m_options.retryMismatch)
        {
            retryOrFail(t, error);
        }
        else
        {
            fail(t, error);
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

    auto callback = [this, id]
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
    };

    t.retryTimer = m_s.after(std::chrono::milliseconds(retryDelayMs(t.attempts)), std::move(callback));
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
