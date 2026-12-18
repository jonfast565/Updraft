#include "updraft/httpserver/HttpServer.h"

#include <QFile>
#include <QJsonDocument>
#include <QPointer>
#include <QSslCertificate>
#include <QSslConfiguration>
#include <QSslKey>
#include <QSslServer>
#include <QTcpServer>
#include <QTcpSocket>
#include <QUrl>

namespace updraft::http {

struct Responder::Impl {
    QPointer<QTcpSocket> socket;
    bool answered = false;
};

Responder::Responder(QTcpSocket *socket) : m(std::make_unique<Impl>()) { m->socket = socket; }
Responder::~Responder() = default;

bool Responder::connected() const
{
    return !m->answered && m->socket && m->socket->state() == QAbstractSocket::ConnectedState;
}

void Responder::send(int status, const QByteArray &body, const Headers &headers)
{
    if (!connected()) return;
    m->answered = true;
    QByteArray out = "HTTP/1.1 " + QByteArray::number(status) + ' ' + reasonPhrase(status) + "\r\n";
    for (const auto &[k, v] : headers) out += k + ": " + v + "\r\n";
    out += "Content-Length: " + QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body;
    m->socket->write(out);
    m->socket->disconnectFromHost();
}

void Responder::sendJson(int status, const QJsonObject &body, Headers headers)
{
    headers.prepend({"Content-Type", "application/json"});
    send(status, QJsonDocument(body).toJson(QJsonDocument::Compact), headers);
}

void Responder::abort()
{
    m->answered = true;
    if (m->socket) m->socket->abort();
}

HttpServer::HttpServer(Options o, Handler h, QObject *parent) : QObject(parent), m_opt(std::move(o)), m_handler(std::move(h)) {}
HttpServer::~HttpServer() = default;

quint16 HttpServer::port() const { return m_server ? m_server->serverPort() : 0; }

bool HttpServer::start(QString *err)
{
    if (!m_opt.tlsCert.isEmpty()) {
        QFile c(m_opt.tlsCert), k(m_opt.tlsKey);
        if (!c.open(QIODevice::ReadOnly) || !k.open(QIODevice::ReadOnly)) { *err = QStringLiteral("cannot read the TLS certificate or key"); return false; }
        QSslConfiguration conf = QSslConfiguration::defaultConfiguration();
        const auto chain = QSslCertificate::fromData(c.readAll(), QSsl::Pem);
        if (chain.isEmpty()) { *err = QStringLiteral("no certificate in %1").arg(m_opt.tlsCert); return false; }
        conf.setLocalCertificateChain(chain);
        const QByteArray keyPem = k.readAll();
        QSslKey key(keyPem, QSsl::Rsa, QSsl::Pem);
        if (key.isNull()) key = QSslKey(keyPem, QSsl::Ec, QSsl::Pem);
        if (key.isNull()) { *err = QStringLiteral("cannot read the private key %1 (RSA or EC, PEM)").arg(m_opt.tlsKey); return false; }
        conf.setPrivateKey(key);
        auto ssl = std::make_unique<QSslServer>();
        ssl->setSslConfiguration(conf);
        m_server = std::move(ssl);
    } else {
        m_server = std::make_unique<QTcpServer>();
    }
    connect(m_server.get(), &QTcpServer::pendingConnectionAvailable, this, &HttpServer::onConnection);
    if (!m_server->listen(QHostAddress(m_opt.bindAddress), m_opt.port)) { *err = m_server->errorString(); return false; }
    return true;
}

void HttpServer::onConnection()
{
    while (QTcpSocket *s = m_server->nextPendingConnection()) {
        auto buf = std::make_shared<QByteArray>();
        auto done = std::make_shared<bool>(false);
        auto responder = std::make_shared<Responder>(s);
        connect(s, &QTcpSocket::disconnected, s, &QObject::deleteLater);
        connect(s, &QTcpSocket::readyRead, this, [this, s, buf, done, responder] {
            if (*done) { s->readAll(); return; }
            buf->append(s->readAll());
            if (buf->size() > m_opt.maxRequest) { *done = true; responder->sendJson(413, {{"ok", false}, {"message", "request too large"}}); return; }
            const qsizetype end = buf->indexOf("\r\n\r\n");
            if (end < 0) return;
            Request r;
            const QList<QByteArray> lines = buf->left(end).split('\n');
            const QList<QByteArray> first = lines.value(0).trimmed().split(' ');
            if (first.size() < 2) { *done = true; responder->sendJson(400, {{"ok", false}, {"message", "bad request"}}); return; }
            r.method = first[0];
            const QByteArray target = first[1];
            const qsizetype q = target.indexOf('?');
            r.path = QUrl::fromPercentEncoding(q < 0 ? target : target.left(q)).toUtf8();
            if (q >= 0) r.query = QUrlQuery(QString::fromUtf8(target.mid(q + 1)));
            for (int i = 1; i < lines.size(); ++i) {
                const qsizetype c = lines[i].indexOf(':');
                if (c > 0) r.headers.insert(lines[i].left(c).trimmed().toLower(), lines[i].mid(c + 1).trimmed());
            }
            bool okLen = true;
            const qsizetype length = r.headers.value("content-length", "0").toLongLong(&okLen);
            if (!okLen || length < 0 || length > m_opt.maxRequest) { *done = true; responder->sendJson(413, {{"ok", false}, {"message", "request too large"}}); return; }
            if (buf->size() < end + 4 + length) return;   // wait for the rest of the body
            r.body = buf->mid(end + 4, length);
            buf->clear();
            *done = true;
            m_handler(responder, r);
        });
    }
}

QByteArray reasonPhrase(int status)
{
    switch (status) {
    case 200: return "OK";
    case 201: return "Created";
    case 202: return "Accepted";
    case 400: return "Bad Request";
    case 401: return "Unauthorized";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 429: return "Too Many Requests";
    default: return status >= 500 ? QByteArray("Internal Server Error") : QByteArray("Error");
    }
}

std::optional<QJsonObject> parseObject(const QByteArray &body)
{
    QJsonParseError e;
    const QJsonDocument d = QJsonDocument::fromJson(body, &e);
    if (e.error != QJsonParseError::NoError || !d.isObject()) return std::nullopt;
    return d.object();
}

bool bearerMatches(const Request &r, const QString &token)
{
    if (token.isEmpty()) return false;
    const QByteArray want = "Bearer " + token.toUtf8(), got = r.headers.value("authorization");
    if (want.size() != got.size()) return false;
    unsigned char diff = 0;
    for (qsizetype i = 0; i < want.size(); ++i) diff |= static_cast<unsigned char>(want[i] ^ got[i]);
    return diff == 0;
}

} // namespace updraft::http
