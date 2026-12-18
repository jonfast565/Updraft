#include "updraft/transfer/DownloadManager.h"
#include "updraft/core/Redirect.h"
#include "updraft/state/StateDb.h"
#include "updraft/io/QtHttpClient.h"

#include <QDir>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QTimer>

namespace updraft {

struct DownloadManager::Task {
    int id = 0;
    DownloadRequest req;
    State state = State::Queued;
    int attempts = 0;
    QFile part;
    std::unique_ptr<QCryptographicHash> hash;
    qint64 received = 0;       // bytes in .part
    qint64 total = -1;
    std::shared_ptr<io::HttpCall> call;
    io::HttpResponse response; // head of the current response (status 0 until it arrives)
    int generation = 0;        // bumped per request, so a late callback of an earlier one is ignored
    QUrl origin;
    bool bodyAccepted = false; // response is 200/206 and we are writing
    bool cancelled = false;
    std::unique_ptr<QTimer> throttle;     // paces a rate-limited download
    std::unique_ptr<QTimer> retryTimer;   // the back-off before the next attempt
    QElapsedTimer progressClock;
    QElapsedTimer rateClock;
    qint64 rateBytes = 0;
    double rate = 0;
    QString partPath() const { return req.destPath + QStringLiteral(".part"); }
};

namespace {
const char *stateName(DownloadManager::State s)
{
    switch (s) {
    case DownloadManager::State::Queued: return "queued";
    case DownloadManager::State::Active: return "active";
    case DownloadManager::State::Waiting: return "waiting";
    case DownloadManager::State::Done: return "done";
    case DownloadManager::State::Failed: return "failed";
    case DownloadManager::State::Cancelled: return "paused";
    }
    return "unknown";
}

bool isRetryableStatus(int s) { return s == 408 || s == 429 || (s >= 500 && s <= 599); }

bool hasHeader(const io::HttpResponse &r, std::string_view name)
{
    for (const auto &h : r.headers)
        if (io::HttpClient::headerNameEquals(h.name, name)) return true;
    return false;
}
} // namespace

DownloadManager::DownloadManager(QNetworkAccessManager *nam, StateDb *db, QObject *parent)
    : QObject(parent), m_nam(nam ? nam : new QNetworkAccessManager(this)), m_http(std::make_unique<io::QtHttpClient>(m_nam)), m_db(db)
{
    qRegisterMetaType<DownloadProgress>();
    qRegisterMetaType<Error>();
    m_factory = [](const QUrl &u) { return QNetworkRequest(u); };
}

DownloadManager::~DownloadManager()
{
    for (auto &t : m_tasks)
        closeReply(*t);
}

DownloadManager::Task *DownloadManager::task(int id)
{
    auto it = m_tasks.find(id);
    return it == m_tasks.end() ? nullptr : it->get();
}

DownloadManager::State DownloadManager::state(int id) const
{
    auto it = m_tasks.constFind(id);
    return it == m_tasks.cend() ? State::Failed : (*it)->state;
}

int DownloadManager::enqueue(const DownloadRequest &req)
{
    int id = 0;
    if (m_db) {
        id = m_db->createDownload(req.request.url().toString().toStdString(), req.destPath.toStdString(), req.expectedSize,
                                  req.expectedSha256.toLower().toStdString());
        if (id <= 0)
            return 0;
    } else {
        id = m_nextLocalId++;
    }
    auto t = std::make_shared<Task>();
    t->id = id;
    t->req = req;
    t->req.expectedSha256 = req.expectedSha256.toLower();
    m_tasks.insert(id, t);
    m_queue.append(id);
    QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
    return id;
}

bool DownloadManager::resume(int id)
{
    if (Task *existing = task(id)) {
        if (existing->state == State::Active || existing->state == State::Queued || existing->state == State::Waiting)
            return true;
        if (existing->state == State::Done)
            return false;
        existing->cancelled = false;
        existing->attempts = 0;
        existing->state = State::Queued;
        m_queue.append(id);
        QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
        return true;
    }
    if (!m_db)
        return false;
    const auto rec = m_db->download(id);
    if (!rec || rec->state == "done")
        return false;
    auto t = std::make_shared<Task>();
    t->id = id;
    t->req.request = m_factory(QUrl(QString::fromStdString(rec->url)));
    t->req.destPath = QString::fromStdString(rec->dest);
    t->req.expectedSize = rec->size;
    t->req.expectedSha256 = QString::fromStdString(rec->sha256);
    m_tasks.insert(id, t);
    m_queue.append(id);
    QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
    return true;
}

void DownloadManager::cancel(int id)
{
    Task *t = task(id);
    if (!t || t->state == State::Done || t->state == State::Failed || t->state == State::Cancelled)
        return;
    t->cancelled = true;
    m_queue.removeAll(id);
    if (t->retryTimer)
        t->retryTimer->stop();
    closeReply(*t);
    if (t->part.isOpen()) {
        t->part.flush();
        t->part.close();
    }
    setState(*t, State::Cancelled);
    emit failed(id, Error{Error::Kind::Cancelled, QStringLiteral("cancelled")});
    QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
}

void DownloadManager::pump()
{
    int active = 0;
    for (const auto &t : std::as_const(m_tasks))
        if (t->state == State::Active || t->state == State::Waiting)
            ++active;
    while (active < m_options.maxConcurrent && !m_queue.isEmpty()) {
        Task *t = task(m_queue.takeFirst());
        if (!t || t->state != State::Queued)
            continue;
        ++active;
        start(*t);
    }
}

bool DownloadManager::openPart(Task &t, bool truncate)
{
    if (t.part.isOpen())
        t.part.close();
    QDir().mkpath(QFileInfo(t.req.destPath).absolutePath());
    t.part.setFileName(t.partPath());
    t.hash = std::make_unique<QCryptographicHash>(QCryptographicHash::Sha256);
    t.received = 0;
    if (truncate) {
        if (!t.part.open(QIODevice::WriteOnly | QIODevice::Truncate))
            return false;
        return true;
    }
    if (!t.part.open(QIODevice::ReadWrite))
        return false;
    // Re-hash what is already on disk so the final digest covers the whole file.
    char buf[64 * 1024];
    qint64 n;
    while ((n = t.part.read(buf, sizeof buf)) > 0) {
        t.hash->addData(QByteArrayView(buf, n));
        t.received += n;
    }
    return n >= 0 && t.part.seek(t.received);
}

void DownloadManager::start(Task &t)
{
    ++t.attempts;
    t.cancelled = false;
    setState(t, State::Active);

    // An existing .part larger than expected is junk.
    const QFileInfo pi(t.partPath());
    const bool truncate = pi.exists() && t.req.expectedSize >= 0 && pi.size() > t.req.expectedSize;
    if (!openPart(t, truncate)) {
        fail(t, Error{Error::Kind::Io, QStringLiteral("cannot open %1: %2").arg(t.partPath(), t.part.errorString())});
        return;
    }
    if (t.req.expectedSize >= 0 && t.received == t.req.expectedSize) {
        completeOrFail(t); // already fully downloaded before a restart
        return;
    }

    io::HttpRequest req = io::QtHttpClient::fromQt(t.req.request);
    if (t.received > 0)
        req.setHeader("Range", "bytes=" + std::to_string(t.received) + "-");
    t.origin = t.req.request.url();
    t.rateClock.start();
    t.progressClock.start();
    t.rateBytes = 0;
    startRequest(t, req, 5);
}

void DownloadManager::startRequest(Task &t, const io::HttpRequest &request, int hopsLeft)
{
    io::HttpRequest req = request;
    // Without an inactivity timeout a silently stalled connection would hang forever.
    if (req.timeoutMs == 0 && m_options.transferTimeoutMs > 0)
        req.timeoutMs = m_options.transferTimeoutMs;
    if (m_options.maxBytesPerSec > 0) {
        req.allowHttp2 = false;
        req.readBufferBytes = size_t(std::max<qint64>(16 * 1024, m_options.maxBytesPerSec / 10));
    }
    t.bodyAccepted = false;
    t.response = {};
    const int id = t.id, gen = ++t.generation;
    auto live = [this, id, gen]() -> Task * {
        Task *tt = task(id);
        return tt && tt->generation == gen && tt->call ? tt : nullptr;
    };

    if (m_options.maxBytesPerSec > 0) {
        if (!t.throttle) {
            t.throttle = std::make_unique<QTimer>();
            t.throttle->setInterval(100);
            connect(t.throttle.get(), &QTimer::timeout, this, [this, id] {
                if (Task *tt = task(id))
                    readAvailable(*tt, m_options.maxBytesPerSec / 10);
            });
        }
        t.throttle->start();
    }

    io::HttpClient::Handlers h;
    h.onResponse = [this, live](const io::HttpResponse &r) {
        if (Task *tt = live()) {
            tt->response = r;
            onResponseHead(*tt);
        }
        return true;
    };
    h.onReadable = [this, live] {
        if (Task *tt = live(); tt && m_options.maxBytesPerSec <= 0)
            readAvailable(*tt, -1);
    };
    h.onDone = [this, live, req, hopsLeft](const base::Error *e) {
        Task *tt = live();
        if (!tt || tt->cancelled)
            return;
        if (!e && tt->response.status >= 300 && tt->response.status < 400 && hasHeader(tt->response, "Location"))
            return redirect(*tt, req, hopsLeft);
        onReplyFinished(*tt, e);
    };
    t.call = m_http->send(req, std::move(h));
}

void DownloadManager::redirect(Task &t, const io::HttpRequest &req, int hopsLeft)
{
    t.call.reset();
    const int status = t.response.status;
    const QUrl from = QUrl::fromEncoded(QByteArray::fromStdString(t.response.url));
    const auto d = net::checkRedirect(t.origin, from, QByteArray::fromStdString(t.response.header("Location")));
    if (d.allowed && !t.req.allowedHosts.isEmpty() && !t.req.allowedHosts.contains(d.target.host(), Qt::CaseInsensitive)) {
        fail(t, Error{Error::Kind::Http, QStringLiteral("redirected to %1, which is not an allowed download host").arg(d.target.host()), status});
        return;
    }
    if (hopsLeft <= 0 || !d.allowed) {
        fail(t, Error{Error::Kind::Http, hopsLeft <= 0 ? QStringLiteral("too many redirects") : d.reason, status});
        return;
    }
    io::HttpRequest next = req;
    next.url = d.target.toEncoded().toStdString();
    if (d.stripAuth)
        next.setHeader("Authorization", "");
    startRequest(t, next, hopsLeft - 1);
}

void DownloadManager::onResponseHead(Task &t)
{
    if (t.bodyAccepted)
        return;
    const int status = t.response.status;
    if (status == 206) {
        // Server must resume exactly where we asked.
        static const QRegularExpression re(QStringLiteral(R"(bytes\s+(\d+)-(\d+)/(\d+|\*))"));
        const auto m = re.match(QString::fromStdString(t.response.header("Content-Range")));
        if (!m.hasMatch() || m.captured(1).toLongLong() != t.received) {
            // Unusable range response: restart from zero on the next attempt.
            openPart(t, true);
            persist(t);
            closeReply(t);
            retryOrFail(t, Error{Error::Kind::Http, QStringLiteral("server returned an unexpected Content-Range"), 206});
            return;
        }
        if (m.captured(3) != u"*")
            t.total = m.captured(3).toLongLong();
        t.bodyAccepted = true;
    } else if (status == 200) {
        if (t.received > 0) {
            // Range ignored: start over.
            if (!openPart(t, true)) {
                closeReply(t);
                fail(t, Error{Error::Kind::Io, t.part.errorString()});
                return;
            }
        }
        bool ok = false;
        const qint64 len = QByteArray::fromStdString(t.response.header("Content-Length")).trimmed().toLongLong(&ok);
        t.total = ok && len >= 0 ? len : t.req.expectedSize;
        t.bodyAccepted = true;
    }
    if (t.bodyAccepted && t.req.expectedSize >= 0 && t.total >= 0 && t.total != t.req.expectedSize) {
        closeReply(t);
        fail(t, Error{Error::Kind::SizeMismatch,
                      QStringLiteral("server reports %1 bytes, manifest says %2").arg(t.total).arg(t.req.expectedSize)});
    }
}

void DownloadManager::readAvailable(Task &t, qint64 budget)
{
    if (!t.call || !t.bodyAccepted)
        return;
    qint64 avail = qint64(t.call->available());
    if (budget >= 0)
        avail = std::min(avail, budget);
    while (avail > 0) {
        const std::string data = t.call->read(size_t(std::min<qint64>(avail, 256 * 1024)));
        if (data.empty())
            break;
        const QByteArrayView chunk(data.data(), qsizetype(data.size()));
        avail -= chunk.size();
        if (t.req.expectedSize >= 0 && t.received + chunk.size() > t.req.expectedSize) {
            closeReply(t);
            openPart(t, true);
            persist(t);
            fail(t, Error{Error::Kind::SizeMismatch, QStringLiteral("server sent more data than expected")});
            return;
        }
        if (t.part.write(chunk.data(), chunk.size()) != chunk.size()) {
            closeReply(t);
            fail(t, Error{Error::Kind::Io, QStringLiteral("write failed: %1").arg(t.part.errorString())});
            return;
        }
        t.hash->addData(chunk);
        t.received += chunk.size();
        t.rateBytes += chunk.size();
    }
    emitProgress(t, false);
}

void DownloadManager::onReplyFinished(Task &t, const base::Error *error)
{
    if (t.throttle)
        t.throttle->stop();
    const int status = t.response.status;
    if (t.bodyAccepted)
        readAvailable(t, -1); // drain whatever is buffered
    t.call.reset();
    if (t.state != State::Active)
        return; // failed while reading
    t.part.flush();
    persist(t);

    // A transport failure (including the inactivity timeout) is retryable like any other network failure.
    if (error && (status == 0 || t.bodyAccepted)) {
        retryOrFail(t, Error{Error::Kind::Network, QString::fromStdString(error->message), status});
        return;
    }
    if (status == 416) {
        // Our .part may already be complete, or the remote file changed: verify, else restart.
        if (t.req.expectedSize >= 0 && t.received == t.req.expectedSize) {
            completeOrFail(t);
        } else {
            openPart(t, true);
            persist(t);
            retryOrFail(t, Error{Error::Kind::Http, QStringLiteral("range not satisfiable"), 416});
        }
        return;
    }
    if (!t.bodyAccepted) {
        const Error e{status == 404 ? Error::Kind::NotFound : Error::Kind::Http,
                      QStringLiteral("HTTP %1").arg(status), status};
        if (isRetryableStatus(status))
            retryOrFail(t, e);
        else
            fail(t, e);
        return;
    }
    if (t.total >= 0 && t.received < t.total) {
        retryOrFail(t, Error{Error::Kind::Network, QStringLiteral("connection closed early"), status});
        return;
    }
    completeOrFail(t);
}

void DownloadManager::completeOrFail(Task &t)
{
    t.part.flush();
    if (t.req.expectedSize >= 0 && t.received != t.req.expectedSize) {
        t.part.close();
        QFile::remove(t.partPath());
        retryOrFail(t, Error{Error::Kind::SizeMismatch,
                             QStringLiteral("got %1 bytes, expected %2").arg(t.received).arg(t.req.expectedSize)});
        return;
    }
    const QString digest = QString::fromLatin1(t.hash->result().toHex());
    if (!t.req.expectedSha256.isEmpty() && digest != t.req.expectedSha256) {
        t.part.close();
        QFile::remove(t.partPath());
        retryOrFail(t, Error{Error::Kind::HashMismatch, QStringLiteral("sha256 mismatch: got %1").arg(digest)});
        return;
    }
    t.part.close();
    QFile::remove(t.req.destPath);
    if (!QFile::rename(t.partPath(), t.req.destPath)) {
        fail(t, Error{Error::Kind::Io, QStringLiteral("cannot move download into place: %1").arg(t.req.destPath)});
        return;
    }
    emitProgress(t, true);
    setState(t, State::Done);
    emit finished(t.id, t.req.destPath);
    QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
}

void DownloadManager::retryOrFail(Task &t, const Error &e)
{
    if (t.attempts >= m_options.maxAttempts) {
        fail(t, e);
        return;
    }
    if (t.part.isOpen())
        t.part.close();
    const int exp = std::min(t.attempts - 1, 16);
    qint64 delay = std::min<qint64>(qint64(m_options.baseRetryDelayMs) << exp, m_options.maxRetryDelayMs);
    delay += QRandomGenerator::global()->bounded(qint64(delay / 4 + 1)); // jitter
    setState(t, State::Waiting, e.message);
    if (!t.retryTimer) {
        t.retryTimer = std::make_unique<QTimer>();
        t.retryTimer->setSingleShot(true);
        const int id = t.id;
        connect(t.retryTimer.get(), &QTimer::timeout, this, [this, id] {
            if (Task *tt = task(id); tt && tt->state == State::Waiting)
                start(*tt);
        });
    }
    t.retryTimer->start(int(delay));
}

void DownloadManager::fail(Task &t, const Error &e)
{
    closeReply(t);
    if (t.part.isOpen())
        t.part.close();
    setState(t, State::Failed, e.message);
    emit failed(t.id, e);
    QMetaObject::invokeMethod(this, &DownloadManager::pump, Qt::QueuedConnection);
}

void DownloadManager::closeReply(Task &t)
{
    if (t.throttle)
        t.throttle->stop();
    if (auto call = std::move(t.call))
        call->abort();
}

void DownloadManager::setState(Task &t, State s, const QString &error)
{
    if (t.state == s && error.isEmpty())
        return;
    t.state = s;
    persist(t, error);
    emit stateChanged(t.id, s);
}

void DownloadManager::persist(Task &t, const QString &error)
{
    if (m_db)
        m_db->updateDownload(t.id, t.received, stateName(t.state), t.attempts, error.toStdString());
}

void DownloadManager::emitProgress(Task &t, bool force)
{
    const qint64 elapsed = t.rateClock.isValid() ? t.rateClock.elapsed() : 0;
    if (elapsed >= 500) {
        const double inst = double(t.rateBytes) * 1000.0 / double(elapsed);
        t.rate = t.rate <= 0 ? inst : 0.7 * t.rate + 0.3 * inst;
        t.rateBytes = 0;
        t.rateClock.restart();
    }
    if (!force && t.progressClock.isValid() && t.progressClock.elapsed() < m_options.progressIntervalMs)
        return;
    t.progressClock.restart();
    persist(t);
    emit progress(DownloadProgress{t.id, t.received, t.total >= 0 ? t.total : t.req.expectedSize, t.rate, t.attempts});
}

} // namespace updraft
