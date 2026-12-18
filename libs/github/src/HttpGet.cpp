#include "HttpGet.h"
#include "updraft/core/Redirect.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <memory>

namespace updraft {

QByteArray HttpResult::header(const QByteArray &name) const
{
    for (const auto &h : headers)
        if (h.first.compare(name, Qt::CaseInsensitive) == 0)
            return h.second;
    return {};
}

namespace {
void doGet(QNetworkAccessManager *nam, QNetworkRequest request, const QUrl &origin, qint64 maxBytes, int hopsLeft,
           std::function<void(Result<HttpResult>)> cb)
{
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    QNetworkReply *reply = nam->get(request);
    auto tooLarge = std::make_shared<bool>(false);

    QObject::connect(reply, &QNetworkReply::downloadProgress, reply, [reply, maxBytes, tooLarge](qint64 rec, qint64 total) {
        if (maxBytes > 0 && (rec > maxBytes || total > maxBytes)) {
            *tooLarge = true;
            reply->abort();
        }
    });

    QObject::connect(reply, &QNetworkReply::finished, reply, [=]() {
        reply->deleteLater();
        if (*tooLarge) {
            cb(Error{Error::Kind::TooLarge, QStringLiteral("response exceeds %1 bytes").arg(maxBytes)});
            return;
        }
        const int status = net::effectiveStatus(reply->url(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), int(reply->error()));
        if (status == 0) {
            cb(Error{Error::Kind::Network, reply->errorString()});
            return;
        }

        if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
            if (hopsLeft <= 0) {
                cb(Error{Error::Kind::Http, QStringLiteral("too many redirects"), status});
                return;
            }
            const auto d = net::checkRedirect(origin, reply->url(), reply->rawHeader("Location"));
            if (!d.allowed) {
                cb(Error{Error::Kind::Http, d.reason, status});
                return;
            }
            QNetworkRequest nr = request;
            nr.setUrl(d.target);
            if (d.stripAuth)
                nr.setRawHeader("Authorization", QByteArray());
            doGet(nam, nr, origin, maxBytes, hopsLeft - 1, cb);
            return;
        }

        HttpResult r;
        r.status = status;
        r.body = reply->readAll();
        r.headers = reply->rawHeaderPairs();
        cb(std::move(r));
    });
}
} // namespace

void httpGet(QNetworkAccessManager *nam, QNetworkRequest request, qint64 maxBytes,
             std::function<void(Result<HttpResult>)> cb)
{
    const QUrl origin = request.url();
    doGet(nam, std::move(request), origin, maxBytes, 5, std::move(cb));
}

} // namespace updraft
