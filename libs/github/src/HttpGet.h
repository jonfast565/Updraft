#pragma once
#include "updraft/core/Result.h"

#include <QByteArray>
#include <QList>
#include <QNetworkRequest>
#include <QPair>
#include <functional>

class QNetworkAccessManager;

namespace updraft {

struct HttpResult {
    int status = 0;
    QByteArray body;
    QList<QPair<QByteArray, QByteArray>> headers;
    QByteArray header(const QByteArray &name) const;
};

// GET with manual redirect handling (max 5 hops). The Authorization header is dropped
// whenever a redirect leaves the original scheme+host+port. Bodies larger than maxBytes
// abort with Error::TooLarge. Any HTTP status is returned as success; callers map it.
void httpGet(QNetworkAccessManager *nam, QNetworkRequest request, qint64 maxBytes,
             std::function<void(Result<HttpResult>)> cb);

} // namespace updraft
