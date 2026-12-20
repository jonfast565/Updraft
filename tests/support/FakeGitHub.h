#pragma once
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QMap>
#include <QObject>
#include <QTcpServer>
#include <QUrl>

#include <atomic>
#include <mutex>

class QTcpSocket;

namespace updraft::test {

// Minimal HTTP/1.1 server emulating the parts of the GitHub REST API Updraft uses:
//   GET /repos/{o}/{r}/releases[?per_page&page]   (Link pagination, ETag/304)
//   GET /repos/{o}/{r}/releases/latest | /tags/{tag}
//   GET /repos/{o}/{r}/releases/assets/{id}       (Accept: octet-stream -> 302 to /dl/{id} on altBaseUrl())
//   GET /repos/{o}/{r}/contents/{path}            (Accept: application/vnd.github.raw)
//   GET /dl/{id}                                  (Range support)
//   POST /repos/{o}/{r}/releases                  (create; 422 if the tag exists)
//   POST /uploads/repos/{o}/{r}/releases/{id}/assets?name=   (upload)
//   PUT  /repos/{o}/{r}/contents/{path}           (create/update with blob-sha guard; 409 on a stale sha)
// with fault injection (5xx, mid-body drops, throttling, rate limiting). Every request is recorded.
class FakeGitHub : public QObject {
    Q_OBJECT
public:
    struct Recorded {
        QByteArray method;
        QByteArray target;
        QHash<QByteArray, QByteArray> headers; // lower-case names
        QByteArray body;
    };

    explicit FakeGitHub(QObject *parent = nullptr);
    bool start();
    QUrl baseUrl() const;     // http://127.0.0.1:port
    QUrl altBaseUrl() const;  // http://localhost:port  (different origin, same server)

    qint64 addAsset(const QString &owner, const QString &repo, const QString &tag, const QString &name,
                    const QByteArray &data);
    void addRelease(const QString &owner, const QString &repo, const QString &tag, bool prerelease = false);
    void setFile(const QString &owner, const QString &repo, const QString &path, const QByteArray &data);
    QByteArray assetData(qint64 id) const { return m_assets.value(id).data; }

    // --- fault injection ---
    std::atomic<int> failNext{0};                // next N requests (any path) answer 500
    std::atomic<qint64> dropDlAfter{-1};         // next /dl response closes the connection after N body bytes (one-shot)
    std::atomic<int> dropDlTimes{1};             // how many /dl responses the drop applies to
    std::atomic<qint64> stallDlAfter{-1};        // next /dl response sends N body bytes then goes silent, socket open (one-shot)
    std::atomic<qint64> throttleBytesPerSec{0};  // /dl body pacing
    std::atomic<bool> honorRange{true};
    QByteArray corruptDlAt;         // non-empty: flip a byte in /dl bodies (one-shot)
    std::atomic<int> pageSize{30};
    // Raw answers by path, written to the socket as given (status line, headers, body), for redirect and framing tests.
    QHash<QString, QByteArray> rawResponses;
    std::atomic<int> rateLimitRemaining{5000};
    QByteArray requiredToken;       // non-empty: write endpoints demand "Authorization: Bearer <token>" (else 401)
    QByteArray fileData(const QString &owner, const QString &repo, const QString &path) const { return m_files.value(owner + u'/' + repo + u'/' + path); }
    QStringList assetNames(const QString &owner, const QString &repo, const QString &tag) const;

    QList<Recorded> requests() const;   // a copy: the server may be recording more
    QList<Recorded> requestsMatching(const QByteArray &prefix) const;

private:
    struct Asset { qint64 id; QString owner, repo, tag, name; QByteArray data; };
    struct Rel { qint64 id; QString owner, repo, tag; bool prerelease; QList<qint64> assets; };

    void onConnection();
    void handle(QTcpSocket *s, const Recorded &req);
    void reply(QTcpSocket *s, int status, const QByteArray &body,
               QList<QPair<QByteArray, QByteArray>> headers = {}, bool head = false);
    void replyJson(QTcpSocket *s, const Recorded &req, const QByteArray &json,
                   QList<QPair<QByteArray, QByteArray>> extra = {});
    void serveDl(QTcpSocket *s, const Recorded &req, qint64 id);
    QByteArray releaseJson(const Rel &r) const;
    QList<QPair<QByteArray, QByteArray>> rateHeaders();

    QTcpServer m_server;
    mutable std::mutex m_mutex;
    QList<Recorded> m_requests;
    QList<Rel> m_releases; // newest first
    QMap<qint64, Asset> m_assets;
    QHash<QString, QByteArray> m_files;
    qint64 m_nextId = 1000;
};

} // namespace updraft::test
