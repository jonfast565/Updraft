#pragma once
#include "updraft/httpserver/Export.h"

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QMap>
#include <QObject>
#include <QPair>
#include <QUrlQuery>
#include <functional>
#include <memory>
#include <optional>

class QTcpServer;
class QTcpSocket;

namespace updraft::http {

struct UPDRAFT_HTTPSERVER_EXPORT Request {
    QByteArray method;
    QByteArray path;                        // percent-decoded, without the query
    QUrlQuery query;
    QMap<QByteArray, QByteArray> headers;   // lower-case names
    QByteArray body;
};

using Headers = QList<QPair<QByteArray, QByteArray>>;

// One request per connection ("Connection: close"), which is all an installer, an agent or an admin tool needs.
// Requests larger than maxRequest bytes are answered 413 and never reach the handler.
class UPDRAFT_HTTPSERVER_EXPORT HttpServer : public QObject {
    Q_OBJECT
public:
    struct Options {
        QString bindAddress = QStringLiteral("127.0.0.1");
        quint16 port = 0;                     // 0 = any free port
        QString tlsCert, tlsKey;              // PEM files: serve HTTPS
        qsizetype maxRequest = 64 * 1024;
    };
    // The handler answers with send()/sendJson() on the socket (now or later; it may also abort it).
    using Handler = std::function<void(QTcpSocket *, const Request &)>;

    HttpServer(Options o, Handler h, QObject *parent = nullptr);
    ~HttpServer() override;
    bool start(QString *err);
    quint16 port() const;
    QString scheme() const { return m_opt.tlsCert.isEmpty() ? QStringLiteral("http") : QStringLiteral("https"); }

private:
    void onConnection();
    Options m_opt;
    Handler m_handler;
    std::unique_ptr<QTcpServer> m_server;
};

UPDRAFT_HTTPSERVER_EXPORT QByteArray reasonPhrase(int status);
UPDRAFT_HTTPSERVER_EXPORT void send(QTcpSocket *s, int status, const QByteArray &body, const Headers &headers = {});
UPDRAFT_HTTPSERVER_EXPORT void sendJson(QTcpSocket *s, int status, const QJsonObject &body, Headers headers = {});
UPDRAFT_HTTPSERVER_EXPORT std::optional<QJsonObject> parseObject(const QByteArray &body);
// "Authorization: Bearer <token>", compared in constant time. An empty token never matches.
UPDRAFT_HTTPSERVER_EXPORT bool bearerMatches(const Request &r, const QString &token);

} // namespace updraft::http
