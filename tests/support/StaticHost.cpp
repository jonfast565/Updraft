#include "StaticHost.h"

#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QRegularExpression>
#include <QTcpSocket>
#include <memory>

namespace updraft::test {

bool StaticHost::start()
{
    connect(&m_server, &QTcpServer::newConnection, this, &StaticHost::onConnection);
    return m_server.listen(QHostAddress::LocalHost);
}

QUrl StaticHost::baseUrl() const { return QUrl(QStringLiteral("http://127.0.0.1:%1/").arg(m_server.serverPort())); }

QList<StaticHost::Recorded> StaticHost::requestsMatching(const QByteArray &part) const
{
    QList<Recorded> r;
    for (const Recorded &x : requests) if (x.target.contains(part)) r << x;
    return r;
}

void StaticHost::onConnection()
{
    while (QTcpSocket *s = m_server.nextPendingConnection()) {
        auto buf = std::make_shared<QByteArray>();
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf] {
            buf->append(s->readAll());
            const qsizetype end = buf->indexOf("\r\n\r\n");
            if (end < 0) return;
            const QList<QByteArray> lines = buf->left(end).split('\n');
            buf->clear();
            Recorded req;
            const QList<QByteArray> rl = lines.value(0).trimmed().split(' ');
            req.method = rl.value(0);
            req.target = rl.value(1);
            for (qsizetype i = 1; i < lines.size(); ++i) {
                const qsizetype c = lines[i].indexOf(':');
                if (c > 0) req.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
            }
            requests.append(req);
            handle(s, req);
        });
    }
}

void StaticHost::reply(QTcpSocket *s, int status, const QByteArray &body, const QList<QPair<QByteArray, QByteArray>> &headers, bool head)
{
    static const QHash<int, QByteArray> reasons = {{200, "OK"}, {206, "Partial Content"}, {302, "Found"}, {304, "Not Modified"}, {400, "Bad Request"},
                                                   {404, "Not Found"}, {405, "Method Not Allowed"}, {416, "Range Not Satisfiable"}, {503, "Service Unavailable"}};
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasons.value(status, "Status") + "\r\n";
    for (const auto &h : headers) out += h.first + ": " + h.second + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n";
    if (!head) out += body;
    s->write(out);
    s->disconnectFromHost();
}

void StaticHost::handle(QTcpSocket *s, const Recorded &req)
{
    if (failNext > 0) { --failNext; reply(s, 503, "try later"); return; }
    if (req.method != "GET" && req.method != "HEAD") { reply(s, 405, {}); return; }
    const QString path = QUrl::fromPercentEncoding(req.target.split('?').value(0));
    if (!redirectSuffix.isEmpty() && redirectTo.isValid() && req.target.endsWith(redirectSuffix)) {
        reply(s, 302, {}, {{"Location", redirectTo.resolved(QUrl(QString::fromUtf8(req.target.mid(1)))).toEncoded()}});
        return;
    }
    if (path.contains(QStringLiteral("..")) || !path.startsWith(u'/')) { reply(s, 400, {}); return; }
    QFile f(m_root + path);
    if (!QFileInfo(f).isFile() || !f.open(QIODevice::ReadOnly)) { reply(s, 404, "not found"); return; }
    const QByteArray data = f.readAll();
    const QByteArray etag = '"' + QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(20) + '"';
    if (req.headers.value("if-none-match") == etag) { reply(s, 304, {}, {{"ETag", etag}}); return; }
    static const QRegularExpression range(QStringLiteral(R"(^bytes=(\d+)-$)"));
    const auto m = range.match(QString::fromLatin1(req.headers.value("range")));
    const bool head = req.method == "HEAD";
    if (m.hasMatch()) {
        const qint64 from = m.captured(1).toLongLong();
        if (from >= data.size()) { reply(s, 416, {}, {{"Content-Range", "bytes */" + QByteArray::number(data.size())}}, head); return; }
        reply(s, 206, data.mid(from), {{"ETag", etag}, {"Content-Range", "bytes " + QByteArray::number(from) + '-' + QByteArray::number(data.size() - 1) + '/' + QByteArray::number(data.size())}}, head);
        return;
    }
    reply(s, 200, data, {{"ETag", etag}, {"Accept-Ranges", "bytes"}}, head);
}

} // namespace updraft::test
