#include "updraft/io/QtHttpClient.h"

#include "Exchange.h"

#include <QByteArray>
#include <QFileInfo>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QObject>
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
    QNetworkRequest request(QUrl::fromEncoded(bytes(r.url)));

    for (const HttpHeader& h : r.headers)
    {
        if (!h.value.empty())
        {
            request.setRawHeader(bytes(h.name), bytes(h.value));
        }
    }

    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::ManualRedirectPolicy);

    if (r.timeoutMs > 0)
    {
        request.setTransferTimeout(r.timeoutMs);
    }

    if (!r.allowHttp2)
    {
        request.setAttribute(QNetworkRequest::Http2AllowedAttribute, false);
    }

    return request;
}

}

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
    const auto matches = [](const std::weak_ptr<HttpCall>& w)
    {
        return w.expired();
    };

    std::erase_if(m_calls, matches);

    const QNetworkRequest networkRequest = toQt(request);
    QNetworkReply* reply = request.method == "GET" && request.body.empty()
                               ? m_nam->get(networkRequest)
                               : m_nam->sendCustomRequest(networkRequest, bytes(request.method), bytes(request.body));

    if (request.readBufferBytes > 0)
    {
        reply->setReadBufferSize(qint64(request.readBufferBytes));
    }

    auto ex = std::make_shared<Exchange>(reply, std::move(handlers));

    // the reply's connections keep the exchange alive until it finishes or is aborted
    auto onMetaDataChanged = [ex]
    {
        ex->onReadyRead();
    };

    QObject::connect(reply, &QNetworkReply::metaDataChanged, reply, std::move(onMetaDataChanged));

    auto onReadyRead = [ex]
    {
        ex->onReadyRead();
    };

    QObject::connect(reply, &QNetworkReply::readyRead, reply, std::move(onReadyRead));

    auto onFinished = [ex]
    {
        ex->onFinished();
    };

    QObject::connect(reply, &QNetworkReply::finished, reply, std::move(onFinished));
    m_calls.push_back(ex);
    return ex;
}

} // namespace updraft::io
