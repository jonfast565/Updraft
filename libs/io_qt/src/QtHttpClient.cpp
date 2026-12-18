#include "updraft/io/QtHttpClient.h"

#include "updraft/core/Redirect.h"

#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>

#include <memory>

namespace updraft::io {

namespace {

QByteArray bytes(const std::string &s) { return QByteArray(s.data(), qsizetype(s.size())); }

QNetworkRequest toQt(const HttpRequest &r)
{
    QNetworkRequest q(QUrl::fromEncoded(bytes(r.url)));
    for (const HttpHeader &h : r.headers)
        if (!h.value.empty()) q.setRawHeader(bytes(h.name), bytes(h.value));
    q.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);
    if (r.timeoutMs > 0) q.setTransferTimeout(r.timeoutMs);
    return q;
}

HttpResponse responseOf(QNetworkReply *reply)
{
    HttpResponse r;
    r.status = net::effectiveStatus(reply->url(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(), int(reply->error()));
    r.url = reply->url().toEncoded().toStdString();
    for (const auto &[n, v] : reply->rawHeaderPairs()) r.headers.push_back({n.toStdString(), v.toStdString()});
    return r;
}

// One exchange: forwards headers once, then data, then the outcome. A handler returning false aborts the reply.
class Exchange {
public:
    Exchange(QNetworkReply *reply, HttpClient::Handlers h) : m_reply(reply), m_h(std::move(h)) {}

    void onReadyRead()
    {
        if (!headersOnce()) return;
        const QByteArray chunk = m_reply->readAll();
        if (!chunk.isEmpty() && m_h.onData && !m_h.onData({chunk.constData(), size_t(chunk.size())})) abort();
    }

    void onFinished()
    {
        m_reply->deleteLater();
        if (m_aborted) return done(base::Error{base::Error::Kind::Cancelled, "cancelled"});
        const HttpResponse r = responseOf(m_reply);
        if (r.status == 0) return done(base::Error{base::Error::Kind::Network, m_reply->errorString().toStdString()});
        onReadyRead();
        if (m_aborted) return done(base::Error{base::Error::Kind::Cancelled, "cancelled"});
        done(std::nullopt);
    }

private:
    // Hands the response head over once; a file URL or an error reply only knows its status at the end.
    bool headersOnce()
    {
        if (m_headersSent) return !m_aborted;
        const HttpResponse r = responseOf(m_reply);
        if (r.status == 0) return false;
        m_headersSent = true;
        if (m_h.onResponse && !m_h.onResponse(r)) abort();
        return !m_aborted;
    }

    void abort()
    {
        m_aborted = true;
        m_reply->abort();
    }

    void done(std::optional<base::Error> e)
    {
        if (m_done) return;
        m_done = true;
        if (m_h.onDone) m_h.onDone(e ? &*e : nullptr);
    }

    QNetworkReply *m_reply;
    HttpClient::Handlers m_h;
    bool m_headersSent = false, m_aborted = false, m_done = false;
};

} // namespace

void QtHttpClient::send(HttpRequest request, Handlers handlers)
{
    const QNetworkRequest q = toQt(request);
    QNetworkReply *reply = request.method == "GET" && request.body.empty()
                               ? m_nam->get(q)
                               : m_nam->sendCustomRequest(q, bytes(request.method), bytes(request.body));
    auto ex = std::make_shared<Exchange>(reply, std::move(handlers));
    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, [ex] { ex->onReadyRead(); });
    QObject::connect(reply, &QNetworkReply::readyRead, reply, [ex] { ex->onReadyRead(); });
    QObject::connect(reply, &QNetworkReply::finished, reply, [ex] { ex->onFinished(); });
}

} // namespace updraft::io
