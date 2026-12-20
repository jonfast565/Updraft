#include "FakeGitHub.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QPointer>
#include <QRegularExpression>
#include <QTcpSocket>
#include <QTimer>
#include <QUrlQuery>
#include <memory>

namespace updraft::test {

FakeGitHub::FakeGitHub(QObject *parent) : QObject(parent)
{
    connect(&m_server, &QTcpServer::newConnection, this, &FakeGitHub::onConnection);
}

bool FakeGitHub::start() { return m_server.listen(QHostAddress::LocalHost, 0); }
QUrl FakeGitHub::baseUrl() const { return QUrl(QStringLiteral("http://127.0.0.1:%1").arg(m_server.serverPort())); }
QUrl FakeGitHub::altBaseUrl() const { return QUrl(QStringLiteral("http://localhost:%1").arg(m_server.serverPort())); }

void FakeGitHub::addRelease(const QString &owner, const QString &repo, const QString &tag, bool prerelease)
{
    for (const Rel &r : m_releases)
        if (r.owner == owner && r.repo == repo && r.tag == tag)
            return;
    m_releases.prepend(Rel{m_nextId++, owner, repo, tag, prerelease, {}});
}

qint64 FakeGitHub::addAsset(const QString &owner, const QString &repo, const QString &tag, const QString &name,
                            const QByteArray &data)
{
    addRelease(owner, repo, tag);
    const qint64 id = m_nextId++;
    m_assets.insert(id, Asset{id, owner, repo, tag, name, data});
    for (Rel &r : m_releases)
        if (r.owner == owner && r.repo == repo && r.tag == tag)
            r.assets.append(id);
    return id;
}

void FakeGitHub::setFile(const QString &owner, const QString &repo, const QString &path, const QByteArray &data)
{
    m_files.insert(owner + u'/' + repo + u'/' + path, data);
}

QStringList FakeGitHub::assetNames(const QString &owner, const QString &repo, const QString &tag) const
{
    QStringList out;
    for (const Asset &a : m_assets)
        if (a.owner == owner && a.repo == repo && a.tag == tag) out << a.name;
    return out;
}

QList<FakeGitHub::Recorded> FakeGitHub::requests() const
{
    std::lock_guard lock(m_mutex);
    return m_requests;
}

QList<FakeGitHub::Recorded> FakeGitHub::requestsMatching(const QByteArray &prefix) const
{
    QList<Recorded> out;
    for (const auto &r : requests())
        if (r.target.startsWith(prefix))
            out.append(r);
    return out;
}

void FakeGitHub::onConnection()
{
    while (QTcpSocket *s = m_server.nextPendingConnection()) {
        auto buf = std::make_shared<QByteArray>();
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf] {
            buf->append(s->readAll());
            const qsizetype end = buf->indexOf("\r\n\r\n");
            if (end < 0)
                return;
            const QList<QByteArray> lines = buf->left(end).split('\n');
            qsizetype contentLength = 0;
            for (qsizetype i = 1; i < lines.size(); ++i)
                if (lines[i].toLower().startsWith("content-length:"))
                    contentLength = lines[i].mid(15).trimmed().toLongLong();
            if (buf->size() < end + 4 + contentLength)
                return;   // body still arriving
            const QByteArray body = buf->mid(end + 4, contentLength);
            buf->clear();
            Recorded req;
            const QList<QByteArray> rl = lines.value(0).trimmed().split(' ');
            req.method = rl.value(0);
            req.target = rl.value(1);
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const qsizetype c = lines[i].indexOf(':');
                if (c > 0)
                    req.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
            }
            req.body = body;
            {
                std::lock_guard lock(m_mutex);
                m_requests.append(req);
            }
            handle(s, req);
        });
    }
}

QList<QPair<QByteArray, QByteArray>> FakeGitHub::rateHeaders()
{
    const QByteArray reset = QByteArray::number(QDateTime::currentSecsSinceEpoch() + 3600);
    return {{"X-RateLimit-Limit", "5000"},
            {"X-RateLimit-Remaining", QByteArray::number(std::max(0, rateLimitRemaining.load()))},
            {"X-RateLimit-Reset", reset}};
}

void FakeGitHub::reply(QTcpSocket *s, int status, const QByteArray &body, QList<QPair<QByteArray, QByteArray>> headers,
                       bool)
{
    static const QHash<int, QByteArray> reasons = {{200, "OK"}, {201, "Created"}, {401, "Unauthorized"}, {409, "Conflict"}, {422, "Unprocessable Entity"}, {206, "Partial Content"}, {302, "Found"},
                                                   {304, "Not Modified"}, {403, "Forbidden"}, {404, "Not Found"},
                                                   {416, "Range Not Satisfiable"}, {500, "Internal Server Error"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "Status") + "\r\n";
    headers.emplaceBack(QByteArray("Content-Length"), QByteArray::number(body.size()));
    headers.emplaceBack(QByteArray("Connection"), "close");
    for (const auto &h : headers)
        out += h.first + ": " + h.second + "\r\n";
    out += "\r\n";
    out += body;
    s->write(out);
    s->disconnectFromHost();
}

void FakeGitHub::replyJson(QTcpSocket *s, const Recorded &req, const QByteArray &json,
                           QList<QPair<QByteArray, QByteArray>> extra)
{
    const QByteArray etag = '"' + QCryptographicHash::hash(json, QCryptographicHash::Sha256).toHex().left(16) + '"';
    extra += rateHeaders();
    extra.emplaceBack(QByteArray("ETag"), etag);
    if (req.headers.value("if-none-match") == etag) {
        // 304s don't consume rate limit on GitHub, and need not repeat Link.
        extra.removeIf([](const auto &h) { return h.first == "Link"; });
        reply(s, 304, {}, extra);
        return;
    }
    --rateLimitRemaining;
    extra.emplaceBack(QByteArray("Content-Type"), "application/json");
    reply(s, 200, json, extra);
}

QByteArray FakeGitHub::releaseJson(const Rel &r) const
{
    QJsonArray assets;
    for (qint64 id : r.assets) {
        const Asset &a = m_assets[id];
        assets.append(QJsonObject{
            {"id", a.id},
            {"name", a.name},
            {"size", a.data.size()},
            {"content_type", "application/octet-stream"},
            {"url", baseUrl().toString() + QStringLiteral("/repos/%1/%2/releases/assets/%3").arg(a.owner, a.repo).arg(a.id)},
            {"browser_download_url", altBaseUrl().toString() + QStringLiteral("/dl/%1").arg(a.id)},
        });
    }
    return QJsonDocument(QJsonObject{{"id", r.id},
                                     {"tag_name", r.tag},
                                     {"name", r.tag},
                                     {"draft", false},
                                     {"prerelease", r.prerelease},
                                     {"published_at", "2026-12-01T10:00:00Z"},
                                     {"assets", assets}})
        .toJson(QJsonDocument::Compact);
}

void FakeGitHub::handle(QTcpSocket *s, const Recorded &req)
{
    if (failNext > 0) {
        --failNext;
        reply(s, 500, R"({"message":"injected failure"})");
        return;
    }
    const QUrl url(QString::fromLatin1(req.target));
    const QString path = url.path();
    const QUrlQuery query(url);
    if (const auto raw = rawResponses.constFind(path); raw != rawResponses.cend()) {
        s->write(*raw);
        s->disconnectFromHost();
        return;
    }

    const bool isWrite = req.method == "POST" || req.method == "PUT";
    if (isWrite && !requiredToken.isEmpty() && req.headers.value("authorization") != "Bearer " + requiredToken) {
        reply(s, 401, R"({"message":"Bad credentials"})");
        return;
    }
    static const QRegularExpression uploadRe(QStringLiteral("^/uploads/repos/([^/]+)/([^/]+)/releases/(\\d+)/assets$"));
    if (auto um = uploadRe.match(path); um.hasMatch() && req.method == "POST") {
        QString tag;
        for (const Rel &r : m_releases)
            if (r.id == um.captured(3).toLongLong() && r.owner == um.captured(1) && r.repo == um.captured(2)) tag = r.tag;
        const QString name = query.queryItemValue("name");
        if (tag.isEmpty() || name.isEmpty()) { reply(s, 404, R"({"message":"Not Found"})"); return; }
        const qint64 id = addAsset(um.captured(1), um.captured(2), tag, name, req.body);
        reply(s, 201, QJsonDocument(QJsonObject{{"id", id}, {"name", name}}).toJson(QJsonDocument::Compact), {{"Content-Type", "application/json"}});
        return;
    }

    static const QRegularExpression dlRe(QStringLiteral("^/dl/(\\d+)$"));
    if (auto m = dlRe.match(path); m.hasMatch()) {
        serveDl(s, req, m.captured(1).toLongLong());
        return;
    }

    static const QRegularExpression repoRe(QStringLiteral("^/repos/([^/]+)/([^/]+)/(.*)$"));
    const auto rm = repoRe.match(path);
    if (!rm.hasMatch()) {
        reply(s, 404, R"({"message":"Not Found"})");
        return;
    }
    if (rateLimitRemaining <= 0) {
        reply(s, 403, R"({"message":"API rate limit exceeded"})", rateHeaders());
        return;
    }
    const QString owner = rm.captured(1), repo = rm.captured(2), rest = rm.captured(3);

    if (rest == u"releases" && req.method == "POST") {
        const QJsonObject b = QJsonDocument::fromJson(req.body).object();
        const QString tag = b.value("tag_name").toString();
        if (tag.isEmpty()) { reply(s, 422, R"({"message":"tag_name is required"})"); return; }
        for (const Rel &r : m_releases)
            if (r.owner == owner && r.repo == repo && r.tag == tag) { reply(s, 422, R"({"message":"Validation Failed: already_exists"})"); return; }
        addRelease(owner, repo, tag, b.value("prerelease").toBool());
        QByteArray json = releaseJson(m_releases.first());
        QJsonObject o = QJsonDocument::fromJson(json).object();
        o["upload_url"] = baseUrl().toString() + QStringLiteral("/uploads/repos/%1/%2/releases/%3/assets{?name,label}").arg(owner, repo).arg(m_releases.first().id);
        reply(s, 201, QJsonDocument(o).toJson(QJsonDocument::Compact), {{"Content-Type", "application/json"}});
        return;
    }
    if (rest.startsWith(u"contents/") && req.method == "PUT") {
        const QString key = owner + u'/' + repo + u'/' + QUrl::fromPercentEncoding(rest.mid(9).toLatin1());
        const QJsonObject b = QJsonDocument::fromJson(req.body).object();
        const QByteArray data = QByteArray::fromBase64(b.value("content").toString().toLatin1());
        const bool exists = m_files.contains(key);
        const QString curSha = exists ? QString::fromLatin1(QCryptographicHash::hash(m_files[key], QCryptographicHash::Sha256).toHex().left(40)) : QString();
        if (exists && b.value("sha").toString().isEmpty()) { reply(s, 422, R"({"message":"\"sha\" wasn't supplied."})"); return; }
        if (exists && b.value("sha").toString() != curSha) { reply(s, 409, R"({"message":"does not match"})"); return; }
        m_files.insert(key, data);
        const QString newSha = QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(40));
        reply(s, exists ? 200 : 201, QJsonDocument(QJsonObject{{"content", QJsonObject{{"sha", newSha}}}}).toJson(QJsonDocument::Compact), {{"Content-Type", "application/json"}});
        return;
    }

    if (rest == u"releases") {
        QList<const Rel *> rels;
        for (const Rel &r : m_releases)
            if (r.owner == owner && r.repo == repo)
                rels.append(&r);
        const int per = std::min(query.queryItemValue("per_page").isEmpty() ? 30 : query.queryItemValue("per_page").toInt(),
                                 pageSize.load());
        const int page = std::max(1, query.queryItemValue("page").toInt());
        QByteArray arr = "[";
        for (int i = (page - 1) * per; i < std::min<int>(rels.size(), page * per); ++i) {
            if (arr.size() > 1)
                arr += ',';
            arr += releaseJson(*rels[i]);
        }
        arr += ']';
        QList<QPair<QByteArray, QByteArray>> extra;
        if (page * per < rels.size()) {
            QUrl next = baseUrl();
            next.setPath(path);
            QUrlQuery nq;
            nq.addQueryItem("per_page", QString::number(per));
            nq.addQueryItem("page", QString::number(page + 1));
            next.setQuery(nq);
            extra.emplaceBack(QByteArray("Link"), "<" + next.toEncoded() + ">; rel=\"next\"");
        }
        replyJson(s, req, arr, extra);
        return;
    }
    if (rest == u"releases/latest" || rest.startsWith(u"releases/tags/")) {
        const QString tag = rest.startsWith(u"releases/tags/") ? QUrl::fromPercentEncoding(rest.mid(14).toLatin1()) : QString();
        for (const Rel &r : m_releases) {
            if (r.owner == owner && r.repo == repo && (tag.isEmpty() ? !r.prerelease : r.tag == tag)) {
                replyJson(s, req, releaseJson(r));
                return;
            }
        }
        reply(s, 404, R"({"message":"Not Found"})", rateHeaders());
        return;
    }
    static const QRegularExpression assetRe(QStringLiteral("^releases/assets/(\\d+)$"));
    if (auto am = assetRe.match(rest); am.hasMatch()) {
        const qint64 id = am.captured(1).toLongLong();
        if (!m_assets.contains(id)) {
            reply(s, 404, R"({"message":"Not Found"})");
            return;
        }
        if (req.headers.value("accept") == "application/octet-stream") {
            // Like GitHub: redirect to storage on another origin.
            reply(s, 302, {}, {{"Location", altBaseUrl().toEncoded() + "/dl/" + QByteArray::number(id)}});
            return;
        }
        reply(s, 200, "{}");
        return;
    }
    if (rest.startsWith(u"contents/")) {
        const QString key = owner + u'/' + repo + u'/' + QUrl::fromPercentEncoding(rest.mid(9).toLatin1());
        if (!m_files.contains(key)) {
            reply(s, 404, R"({"message":"Not Found"})", rateHeaders());
            return;
        }
        if (!req.headers.value("accept").contains("raw")) {   // metadata form, used by publishers to read the blob sha
            const QByteArray data = m_files.value(key);
            reply(s, 200, QJsonDocument(QJsonObject{{"sha", QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(40))},
                                                   {"content", QString::fromLatin1(data.toBase64())}}).toJson(QJsonDocument::Compact),
                  {{"Content-Type", "application/json"}});
            return;
        }
        replyJson(s, req, m_files.value(key));
        return;
    }
    reply(s, 404, R"({"message":"Not Found"})");
}

void FakeGitHub::serveDl(QTcpSocket *s, const Recorded &req, qint64 id)
{
    if (!m_assets.contains(id)) {
        reply(s, 404, "not found");
        return;
    }
    QByteArray data = m_assets[id].data;
    if (!corruptDlAt.isEmpty()) {
        const qsizetype pos = corruptDlAt.toLongLong();
        data[pos] = char(data[pos] ^ 0xFF);
        corruptDlAt.clear();
    }
    const qint64 total = data.size();
    qint64 start = 0;
    int status = 200;
    QList<QPair<QByteArray, QByteArray>> headers{{"Content-Type", "application/octet-stream"},
                                                 {"Accept-Ranges", "bytes"}};
    static const QRegularExpression rangeRe(QStringLiteral(R"(^bytes=(\d+)-$)"));
    if (const auto m = rangeRe.match(QString::fromLatin1(req.headers.value("range"))); m.hasMatch() && honorRange) {
        start = m.captured(1).toLongLong();
        if (start >= total) {
            reply(s, 416, {}, {{"Content-Range", "bytes */" + QByteArray::number(total)}});
            return;
        }
        status = 206;
        headers.append({"Content-Range", "bytes " + QByteArray::number(start) + '-' + QByteArray::number(total - 1)
                                             + '/' + QByteArray::number(total)});
    }
    const QByteArray body = data.mid(start);

    qint64 dropAt = -1;
    if (dropDlAfter >= 0 && dropDlTimes > 0) {
        dropAt = dropDlAfter;
        if (--dropDlTimes == 0)
            dropDlAfter = -1;
    }

    QByteArray head = "HTTP/1.1 " + QByteArray::number(status) + (status == 206 ? " Partial Content" : " OK") + "\r\n";
    headers.emplaceBack(QByteArray("Content-Length"), QByteArray::number(body.size()));
    headers.emplaceBack(QByteArray("Connection"), "close");
    for (const auto &h : headers)
        head += h.first + ": " + h.second + "\r\n";
    head += "\r\n";
    s->write(head);

    if (stallDlAfter >= 0) {
        s->write(body.left(stallDlAfter));
        stallDlAfter = -1;
        return; // silence: keep the socket open and send nothing more
    }

    const qint64 limit = dropAt >= 0 ? std::min<qint64>(dropAt, body.size()) : body.size();
    if (throttleBytesPerSec <= 0) {
        s->write(body.left(limit));
        if (dropAt >= 0) {
            // Graceful close (FIN) before Content-Length is reached: the client sees a short body.
            // abort() would send RST, which can discard bytes still in flight.
            s->disconnectFromHost();
        } else {
            s->disconnectFromHost();
        }
        return;
    }
    // Paced body: write a slice every 50 ms.
    auto offset = std::make_shared<qint64>(0);
    const qint64 slice = std::max<qint64>(1, throttleBytesPerSec / 20);
    QPointer<QTcpSocket> sock(s);
    auto *timer = new QTimer(s);
    connect(timer, &QTimer::timeout, s, [=] {
        if (!sock)
            return;
        const qint64 n = std::min(slice, limit - *offset);
        if (n > 0) {
            sock->write(body.mid(*offset, n));
            *offset += n;
        }
        if (*offset >= limit) {
            timer->stop();
            if (dropAt >= 0) {
                sock->disconnectFromHost();
            } else {
                sock->disconnectFromHost();
            }
        }
    });
    timer->start(50);
}

} // namespace updraft::test
