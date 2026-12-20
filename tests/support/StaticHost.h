#pragma once
#include <QByteArray>
#include <QHash>
#include <QList>
#include <QUrl>

#include <atomic>
#include <memory>

namespace updraft::test {

// A static web server over a folder, like an S3 bucket or a CDN in front of one: GET and HEAD only, strong ETags
// (If-None-Match -> 304), single byte ranges (Range -> 206), and fault injection. Every request is recorded.
class StaticHost {
public:
    struct Recorded {
        QByteArray method, target;
        QHash<QByteArray, QByteArray> headers;   // lower-case names
    };
    explicit StaticHost(QString root);
    ~StaticHost();
    bool start();
    QUrl baseUrl() const;   // http://127.0.0.1:port/

    std::atomic<int> failNext{0};   // the next N requests answer 503
    QByteArray redirectSuffix;   // requests whose path ends with this answer 302 ...
    QUrl redirectTo;             // ... to the same path on this base (another origin)

    QList<Recorded> requests() const;   // a copy: the server may be recording more
    QList<Recorded> requestsMatching(const QByteArray &part) const;

private:
    struct Impl;
    std::unique_ptr<Impl> d;
};

} // namespace updraft::test
