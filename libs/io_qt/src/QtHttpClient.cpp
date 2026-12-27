#include "updraft/io/QtHttpClient.h"

#include <QNetworkAccessManager>
#include <QFileInfo>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>

#include <memory>

namespace updraft::io
{

namespace
{

QByteArray bytes(const std::string& s)
{
    return QByteArray(s.data(), qsizetype(s.size()));
}

QNetworkRequest toQt(const HttpRequest& r)
{
    QNetworkRequest q(QUrl::fromEncoded(bytes(r.url)));

    for (const HttpHeader& h : r.headers)
    {
        if (!h.value.empty())
        {
            q.setRawHeader(bytes(h.name), bytes(h.value));
        }
    }

    q.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    if (r.timeoutMs > 0)
    {
        q.setTransferTimeout(r.timeoutMs);
    }

    if (!r.allowHttp2)
    {
        q.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    }

    return q;
}

// A local file answers with Qt's content codes, not an HTTP status: they become the status a server would give.
int effectiveStatus(const QUrl& url, int httpStatus, int networkError)
{
    if (!url.isLocalFile())
    {
        return httpStatus;
    }

    constexpr int kContentNotFound = 203, kContentAccessDenied = 201;

    if (networkError == kContentNotFound)
    {
        return 404;
    }

    if (networkError == kContentAccessDenied)
    {
        return 403;
    }

    const QFileInfo fi(url.toLocalFile());

    if (networkError != 0)
    {
        return fi.isDir() ? 404 : 0; // a directory is not a document
    }

    return fi.isFile() ? 200 : 404;
}

HttpResponse responseOf(QNetworkReply* reply)
{
    HttpResponse r;
    r.status = effectiveStatus(reply->url(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                               int(reply->error()));
    r.url = reply->url().toEncoded().toStdString();

    for (const auto& [n, v] : reply->rawHeaderPairs())
    {
        r.headers.push_back({ n.toStdString(), v.toStdString() });
    }

    return r;
}

// Qt's codes 1-199 are transport and proxy failures; 200 and up mirror an HTTP status or a protocol answer.
bool transportFailure(QNetworkReply::NetworkError e)
{
    return e > QNetworkReply::NoError && e < QNetworkReply::ContentAccessDenied;
}

// One exchange: forwards the head once, then data (pushed or announced), then the outcome.
class Exchange : public HttpCall
{
public:
    Exchange(QNetworkReply* reply, HttpClient::Handlers h)
        : m_reply(reply),
          m_h(std::move(h))
    {}

    // Safe from inside a handler: the reply (and the connections that keep this exchange alive) goes away later.
    void abort() override
    {
        m_done = true;

        if (QNetworkReply* r = m_reply)
        {
            m_reply = nullptr;
            r->abort();
            r->deleteLater();
        }
    }

    bool timedOut() const override { return m_timedOut; }

    std::size_t available() const override { return m_reply ? std::size_t(m_reply->bytesAvailable()) : 0; }

    std::string read(std::size_t maxBytes) override
    {
        if (!m_reply)
        {
            return {};
        }

        const QByteArray b = m_reply->read(qint64(maxBytes));
        return b.toStdString();
    }

    void onReadyRead()
    {
        if (m_done || !headersOnce())
        {
            return;
        }

        if (!m_h.onData)
        {
            if (m_reply && m_reply->bytesAvailable() > 0 && m_h.onReadable)
            {
                m_h.onReadable();
            }

            return;
        }

        const QByteArray chunk = m_reply->readAll();
        if (!chunk.isEmpty() && !m_h.onData({ chunk.constData(), size_t(chunk.size()) }))
        {
            cancel();
        }
    }

    void onFinished()
    {
        if (m_done || !m_reply)
        {
            return;
        }

        QNetworkReply* reply = m_reply;
        reply->deleteLater();

        if (m_cancelled)
        {
            return done(base::Error
            {
                base::Error::Kind::Cancelled,
                "cancelled"
            });
        }

        const HttpResponse r = responseOf(reply);
        m_timedOut =
            reply->error() == QNetworkReply::TimeoutError || reply->error() == QNetworkReply::OperationCanceledError;

        if (r.status == 0)
        {
            return done(base::Error
            {
                base::Error::Kind::Network,
                reply->errorString().toStdString()
            });
        }

        onReadyRead();

        if (m_cancelled)
        {
            return done(base::Error
            {
                base::Error::Kind::Cancelled,
                "cancelled"
            });
        }

        // Qt reports its transfer timeout as OperationCanceledError; our own aborts never get here.
        m_timedOut =
            reply->error() == QNetworkReply::TimeoutError || reply->error() == QNetworkReply::OperationCanceledError;

        if (transportFailure(reply->error()))
        {
            return done(base::Error
            {
                base::Error::Kind::Network,
                reply->errorString().toStdString(),
                r.status
            });
        }

        done(std::nullopt);
    }

private:
    // Hands the head over once; a file URL or a failed reply only knows its status at the end.
    bool headersOnce()
    {
        if (m_headersSent)
        {
            return !m_cancelled && m_reply;
        }

        const HttpResponse r = responseOf(m_reply);

        if (r.status == 0)
        {
            return false;
        }

        m_headersSent = true;

        if (m_h.onResponse && !m_h.onResponse(r))
        {
            cancel();
        }

        return !m_cancelled && !m_done && m_reply;
    }

    void cancel()
    {
        m_cancelled = true;

        if (m_reply)
        {
            m_reply->abort();
        }
    }

    void done(std::optional<base::Error> e)
    {
        if (m_done)
        {
            return;
        }

        m_done = true;

        if (m_h.onDone)
        {
            m_h.onDone(e ? &*e : nullptr);
        }
    }

    QPointer<QNetworkReply> m_reply;
    HttpClient::Handlers m_h;
    bool m_headersSent = false, m_cancelled = false, m_done = false, m_timedOut = false;
};

} // namespace

QtHttpClient::~QtHttpClient()
{
    for (const auto& w : m_calls)
    {
        if (auto call = w.lock())
        {
            call->abort();
        }
    }
}

std::shared_ptr<HttpCall> QtHttpClient::send(HttpRequest request, Handlers handlers)
{
    std::erase_if(m_calls,
                  [](const std::weak_ptr<HttpCall>& w)
                  {
                      return w.expired();
                  });
    const QNetworkRequest q = toQt(request);
    QNetworkReply* reply = request.method == "GET" && request.body.empty()
                               ? m_nam->get(q)
                               : m_nam->sendCustomRequest(q, bytes(request.method), bytes(request.body));

    if (request.readBufferBytes > 0)
    {
        reply->setReadBufferSize(qint64(request.readBufferBytes));
    }

    auto ex = std::make_shared<Exchange>(reply, std::move(handlers));
    // the reply's connections keep the exchange alive until it finishes or is aborted
    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply,
                     [ex]
                     {
                         ex->onReadyRead();
                     });
    QObject::connect(reply, &QNetworkReply::readyRead, reply,
                     [ex]
                     {
                         ex->onReadyRead();
                     });
    QObject::connect(reply, &QNetworkReply::finished, reply,
                     [ex]
                     {
                         ex->onFinished();
                     });
    m_calls.push_back(ex);
    return ex;
}

} // namespace updraft::io
