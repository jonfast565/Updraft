#pragma once
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QObject>
#include <QTcpServer>
#include <QUrl>

class QTcpSocket;

namespace updraft::test {

// A static web server over a folder, like an S3 bucket or a CDN in front of one: GET and HEAD only, strong ETags
// (If-None-Match -> 304), single byte ranges (Range -> 206), and fault injection. Every request is recorded.
class StaticHost : public QObject {
    Q_OBJECT
public:
    struct Recorded {
        QByteArray method, target;
        QHash<QByteArray, QByteArray> headers;   // lower-case names
    };
    explicit StaticHost(QString root, QObject *parent = nullptr) : QObject(parent), m_root(std::move(root)) {}
    bool start();
    QUrl baseUrl() const;   // http://127.0.0.1:port/

    int failNext = 0;            // the next N requests answer 503
    QByteArray redirectSuffix;   // requests whose path ends with this answer 302 ...
    QUrl redirectTo;             // ... to the same path on this base (another origin)

    QList<Recorded> requests;
    QList<Recorded> requestsMatching(const QByteArray &part) const;

private:
    void onConnection();
    void handle(QTcpSocket *s, const Recorded &req);
    static void reply(QTcpSocket *s, int status, const QByteArray &body, const QList<QPair<QByteArray, QByteArray>> &headers = {}, bool head = false);

    QString m_root;
    QTcpServer m_server;
};

} // namespace updraft::test
