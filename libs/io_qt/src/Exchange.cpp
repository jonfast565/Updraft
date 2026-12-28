#include "Exchange.h"

#include "updraft/base/Error.h"
#include "updraft/io/HttpResponse.h"

#include <QByteArray>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

namespace updraft::io
{

int Exchange::effectiveStatus(const QUrl& url, int httpStatus, int networkError)
{
    if (!url.isLocalFile())
    {
        return httpStatus;
    }

    constexpr int kContentNotFound = 203;
    constexpr int kContentAccessDenied = 201;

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

HttpResponse Exchange::responseOf(QNetworkReply* reply)
{
    HttpResponse response;
    response.status = effectiveStatus(reply->url(), reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt(),
                                      int(reply->error()));
    response.url = reply->url().toEncoded().toStdString();

    for (const auto& [n, v] : reply->rawHeaderPairs())
    {
        response.headers.push_back({ n.toStdString(), v.toStdString() });
    }

    return response;
}

void Exchange::abort()
{
    m_done = true;

    if (QNetworkReply* reply = m_reply)
    {
        m_reply = nullptr;
        reply->abort();
        reply->deleteLater();
    }
}

std::string Exchange::read(std::size_t maxBytes)
{
    if (!m_reply)
    {
        return {};
    }

    const QByteArray content = m_reply->read(qint64(maxBytes));

    return content.toStdString();
}

void Exchange::onReadyRead()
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

void Exchange::onFinished()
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

    const HttpResponse response = responseOf(reply);

    m_timedOut =
        reply->error() == QNetworkReply::TimeoutError || reply->error() == QNetworkReply::OperationCanceledError;

    if (response.status == 0)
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
            response.status
        });
    }

    done(std::nullopt);
}

bool Exchange::headersOnce()
{
    if (m_headersSent)
    {
        return !m_cancelled && m_reply;
    }

    const HttpResponse response = responseOf(m_reply);

    if (response.status == 0)
    {
        return false;
    }

    m_headersSent = true;

    if (m_h.onResponse && !m_h.onResponse(response))
    {
        cancel();
    }

    return !m_cancelled && !m_done && m_reply;
}

void Exchange::done(std::optional<base::Error> e)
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

} // namespace updraft::io
